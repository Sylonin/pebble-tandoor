// Tandoor's phone side: the bridge between the watch (AppMessage) and a Tandoor server (REST),
// and the answers to the settings page. The server address, the API token and the settings live
// in localStorage. tandoor.js holds the logic that needs no Pebble or XHR.
//
// The SDK bundles this file with webpack 1, whose parser takes ES2015 only: no async/await, no `**`.

var tandoor = require('./tandoor');
var shopping = require('./shopping');

// Watch -> phone
var CMD_HELLO = 1;
var CMD_LIST = 2;
var CMD_RECIPE = 3;
var CMD_COOKED = 4;
var CMD_SHOPPING = 5;
var CMD_SHOP_ACT = 6;
// Phone -> watch
var CMD_READY = 10;
var CMD_STATUS = 11;
var CMD_SETTINGS = 12;
var CMD_ITEMS = 13;
var CMD_RECIPE_HEAD = 14;
var CMD_INGREDIENTS = 15;
var CMD_STEP = 16;
var CMD_DONE = 17;
var CMD_ERROR = 18;
var CMD_RESULT = 19;
var CMD_SHOP = 20;
var CMD_SHOP_SYNC = 21;

var STATE_READY = 0;
var STATE_NOT_SET_UP = 1;

// SHOPPING Flags
var SHOP_FROM_COPY = 1;
// SHOP Flags
var SHOP_OFFLINE = 1;
var SHOP_UNSYNCED = 2;

var KIND = tandoor.KIND;

var REQUEST_TIMEOUT_MS = 15000;
// The watch gives up on a request after 25 s, so PKJS reports its own failure first, however many
// requests the answer takes.
var JOB_BUDGET_MS = 22000;
var MIN_REQUEST_MS = 1500;
var NACK_RETRIES = 2;
var NACK_RETRY_MS = 400;
var PLAN_CACHE_MS = 10 * 60 * 1000;
// While checks wait to sync, how often to try again.
var SYNC_RETRY_MS = 30000;

// Storage. The keys are in docs/design.md.

function readItem(key) {
  try {
    var value = localStorage.getItem(key);
    return value === null || value === undefined ? '' : String(value);
  } catch (_e) {
    return '';
  }
}

function writeItem(key, value) {
  try {
    localStorage.setItem(key, value);
    return true;
  } catch (e) {
    console.log('localStorage write failed for ' + key + ': ' + e);
    return false;
  }
}

function removeItem(key) {
  try {
    localStorage.removeItem(key);
  } catch (e) {
    console.log('localStorage remove failed for ' + key + ': ' + e);
  }
}

function loadSettings() {
  var raw = null;
  try {
    raw = JSON.parse(readItem('settings') || 'null');
  } catch (_e) {
    raw = null;
  }
  return tandoor.cleanSettings(raw);
}

function savedServer() {
  return tandoor.normalizeServer(readItem('server'));
}

// The server and token, or null until both are saved.
function account() {
  var server = savedServer();
  var token = readItem('token').trim();
  return server !== '' && token !== '' ? { server: server, token: token } : null;
}

// Serial AppMessage queue: one message in flight, NACKs retried after a short delay. A group is a
// set of messages delivered whole or abandoned together; an owner is the request they answer.

var queue = [];
var inFlight = null;

function enqueue(messages, owner) {
  var group = {};
  for (var i = 0; i < messages.length; i++) {
    queue.push({ msg: messages[i], group: group, owner: owner || null, tries: 0, dead: false });
  }
  pump();
}

function removeEntry(entry) {
  var at = queue.indexOf(entry);
  if (at !== -1) queue.splice(at, 1);
}

function abandonGroup(group) {
  queue = queue.filter(function (entry) {
    return entry.group !== group;
  });
}

// Drops what a request has not sent yet. A message already on its way can't be recalled; it is
// marked so a NACK doesn't resend it.
function dropQueued(owner) {
  queue = queue.filter(function (entry) {
    if (entry.owner !== owner) return true;
    if (entry === inFlight) {
      entry.dead = true;
      return true;
    }
    return false;
  });
}

function pump() {
  while (!inFlight && queue.length > 0 && queue[0].dead) queue.shift();
  if (inFlight || queue.length === 0) return;
  var entry = queue[0];
  var settled = false;
  inFlight = entry;

  function ack() {
    if (settled) return;
    settled = true;
    inFlight = null;
    removeEntry(entry);
    pump();
  }

  function nack() {
    if (settled) return;
    settled = true;
    entry.tries++;
    if (!entry.dead && entry.tries <= NACK_RETRIES) {
      setTimeout(function () {
        inFlight = null;
        pump();
      }, entry.tries * NACK_RETRY_MS);
      return;
    }
    inFlight = null;
    if (entry.dead) {
      removeEntry(entry);
    } else {
      console.log('The watch did not take message ' + entry.msg.Cmd + '; dropping its answer.');
      abandonGroup(entry.group);
    }
    pump();
  }

  try {
    Pebble.sendAppMessage(entry.msg, ack, nack);
  } catch (e) {
    console.log('sendAppMessage threw: ' + e);
    nack();
  }
}

// HTTP. One request at a time per call; callback(err, data) runs once. err is null or
// { code, text, status } as tandoor.errorFor gives it, and data is the parsed JSON.
//   options: method, server, token, path, body (POST), timeout (ms), context ('save', 'write')
// The handle's abort() stops the callback from ever running.

function http(options, callback) {
  var context = options.context;
  var finished = false;
  var xhr = null;
  var watchdog = null;

  function finish(err, data) {
    if (finished) return;
    finished = true;
    clearTimeout(watchdog);
    callback(err, data);
  }

  var handle = {
    abort: function () {
      if (finished) return;
      finished = true;
      clearTimeout(watchdog);
      try {
        if (xhr) xhr.abort();
      } catch (_e) {
        // Nothing to stop: the request had already ended.
      }
    }
  };

  try {
    xhr = new XMLHttpRequest();
    xhr.open(options.method, options.server + options.path, true);
    xhr.setRequestHeader('Authorization', 'Bearer ' + options.token);
    xhr.setRequestHeader('Accept', 'application/json');
    if (options.body) xhr.setRequestHeader('Content-Type', 'application/json');
    xhr.timeout = options.timeout;
    xhr.onload = function () {
      var status = xhr.status;
      if (status < 200 || status >= 300) {
        finish(tandoor.errorFor(status, context), null);
        return;
      }
      var text = xhr.responseText;
      var data = null;
      if (text) {
        try {
          data = JSON.parse(text);
        } catch (_e) {
          finish(tandoor.errorFor(-1, context), null);
          return;
        }
      } else if (options.method === 'GET') {
        finish(tandoor.errorFor(-1, context), null);
        return;
      }
      finish(null, data);
    };
    xhr.onerror = function () {
      finish(tandoor.errorFor(0, context), null);
    };
    xhr.ontimeout = xhr.onerror;
    // For a runtime that ignores xhr.timeout.
    watchdog = setTimeout(function () {
      try {
        xhr.abort();
      } catch (_e) {
        // Already ended.
      }
      finish(tandoor.errorFor(0, context), null);
    }, options.timeout + 1000);
    xhr.send(options.body ? JSON.stringify(options.body) : null);
  } catch (e) {
    console.log('Request failed to start: ' + e);
    finish(tandoor.errorFor(0, context), null);
  }
  return handle;
}

// Jobs. A list, a recipe or the shopping list is a job. A newer job in the same slot supersedes the
// older one: its requests are aborted and its answers it hasn't sent yet are dropped, so a screen
// the user left doesn't hold up the one they opened. The shopping list has a slot of its own,
// because its window stays open under the recipes it opens. Writes are not jobs: they must not be
// cut short.

var jobs = {};

function cancelJob(job) {
  if (!job || job.cancelled) return;
  job.cancelled = true;
  job.requests.forEach(function (handle) {
    handle.abort();
  });
  job.requests = [];
  dropQueued(job);
}

function cancelJobs() {
  Object.keys(jobs).forEach(function (slot) {
    cancelJob(jobs[slot]);
  });
}

function startJob(req, slot) {
  cancelJob(jobs[slot]);
  jobs[slot] = { req: req, cancelled: false, requests: [], deadline: Date.now() + JOB_BUDGET_MS };
  return jobs[slot];
}

function reply(job, messages) {
  if (!job.cancelled) enqueue(messages, job);
}

function replyError(job, err) {
  reply(job, [{ Cmd: CMD_ERROR, Req: job.req, State: err.code, Text: err.text }]);
}

// Runs a step of a job. When it throws, as a surprising answer from the server can make it, the
// watch gets an error instead of silence.
function attempt(job, fn) {
  try {
    fn();
  } catch (e) {
    console.log('Request ' + job.req + ' failed: ' + e);
    replyError(job, tandoor.errorFor(-1));
  }
}

function jobGet(job, acct, path, callback) {
  var left = job.deadline - Date.now();
  if (left < MIN_REQUEST_MS) {
    callback(tandoor.errorFor(0), null);
    return;
  }
  var handle = http({
    method: 'GET',
    server: acct.server,
    token: acct.token,
    path: path,
    timeout: Math.min(REQUEST_TIMEOUT_MS, left)
  }, function (err, data) {
    job.requests = job.requests.filter(function (other) {
      return other !== handle;
    });
    if (!job.cancelled) {
      attempt(job, function () {
        callback(err, data);
      });
    }
  });
  job.requests.push(handle);
}

// What the lists teach about books and keywords, so the next list needn't ask.
var bookFilters = {}; // book id -> saved filter id, 0 for none
var keywordNames = {}; // keyword id -> name
var plan = null; // { day, at, records }

function resetCaches() {
  bookFilters = {};
  keywordNames = {};
  plan = null;
}

function learn(learned) {
  Object.keys(learned.books).forEach(function (id) {
    bookFilters[id] = learned.books[id];
  });
  Object.keys(learned.keywords).forEach(function (id) {
    keywordNames[id] = learned.keywords[id];
  });
}

// Messages to the watch

function statusMessages() {
  var settings = loadSettings();
  return [
    { Cmd: CMD_STATUS, State: account() ? STATE_READY : STATE_NOT_SET_UP, Text: tandoor.hostOf(savedServer()) },
    { Cmd: CMD_SETTINGS, Backlight: settings.backlight, Sound: settings.sound }
  ];
}

function itemsMessages(req, result) {
  var chunks = tandoor.packRecords(result.records);
  if (chunks.length === 0) chunks = [{ start: 0, count: 0, data: '' }];
  return chunks.map(function (chunk, i) {
    return {
      Cmd: CMD_ITEMS,
      Req: req,
      Index: result.index + chunk.start,
      Data: chunk.data,
      Done: i === chunks.length - 1 ? 1 : 0,
      More: result.more ? 1 : 0,
      Total: result.total
    };
  });
}

function recipeMessages(req, recipe, requestedId) {
  var messages = [{
    Cmd: CMD_RECIPE_HEAD,
    Req: req,
    Id: recipe.id || requestedId,
    Name: recipe.name,
    Desc: recipe.description,
    Servings: recipe.servings,
    ServText: recipe.servingsText,
    Time1: recipe.workingTime,
    Time2: recipe.waitingTime,
    Rating: recipe.rating,
    Count: recipe.steps.length,
    Total: recipe.ingredients.length,
    Sub: recipe.keywords
  }];
  tandoor.packRecords(recipe.ingredients).forEach(function (chunk) {
    messages.push({ Cmd: CMD_INGREDIENTS, Req: req, Index: chunk.start, Data: chunk.data });
  });
  recipe.steps.forEach(function (step, index) {
    messages.push({
      Cmd: CMD_STEP,
      Req: req,
      Index: index,
      Name: step.name,
      Text: step.text,
      Time1: step.seconds,
      Flags: step.flags
    });
  });
  messages.push({ Cmd: CMD_DONE, Req: req });
  return messages;
}

// Lists

// The whole meal plan, sorted. Page 1 always asks again; later pages come from the copy.
function loadPlan(job, acct, page, today, callback) {
  if (page > 1 && plan && plan.day === today && Date.now() - plan.at < PLAN_CACHE_MS) {
    callback(null, tandoor.pageOf(plan.records, page));
    return;
  }
  jobGet(job, acct, tandoor.listPath(KIND.PLAN, 0, 1, '', { today: today }), function (err, answer) {
    if (err) {
      callback(err, null);
      return;
    }
    plan = { day: today, at: Date.now(), records: tandoor.parsePlan(answer, today) };
    callback(null, tandoor.pageOf(plan.records, page));
  });
}

// A book defined by a saved filter lists its recipes through that filter, not through the book.
function loadFilterId(job, acct, bookId, callback) {
  if (bookFilters[bookId] !== undefined) {
    callback(null, bookFilters[bookId]);
    return;
  }
  jobGet(job, acct, '/api/recipe-book/' + bookId + '/', function (err, book) {
    if (err) {
      callback(err, null);
      return;
    }
    bookFilters[bookId] = tandoor.bookFilterId(book);
    callback(null, bookFilters[bookId]);
  });
}

function loadKeywordName(job, acct, keywordId, callback) {
  if (keywordNames[keywordId] !== undefined) {
    callback(null, keywordNames[keywordId]);
    return;
  }
  jobGet(job, acct, '/api/keyword/' + keywordId + '/', function (err, keyword) {
    if (err) {
      callback(err, null);
      return;
    }
    keywordNames[keywordId] = tandoor.isObject(keyword) ? tandoor.cleanLine(keyword.name || keyword.label, tandoor.LIMIT.title) : '';
    callback(null, keywordNames[keywordId]);
  });
}

function onList(payload) {
  var req = tandoor.toId(payload.Req);
  var kind = tandoor.toId(payload.Kind);
  var id = tandoor.toId(payload.Id);
  var page = Math.max(1, tandoor.toId(payload.Page));
  var query = typeof payload.Query === 'string' ? payload.Query : '';
  var job = startJob(req, 'browse');
  var acct = account();
  if (!acct) {
    replyError(job, tandoor.notSetUp());
    return;
  }
  var today = tandoor.isoDate(new Date());

  function deliver(err, result) {
    var shown = result;
    if (err) {
      // Past the last page Tandoor answers 404; the list is complete.
      if (err.status !== 404 || page === 1 || kind === KIND.PLAN) {
        replyError(job, err);
        return;
      }
      shown = { records: [], index: (page - 1) * tandoor.PAGE_SIZE, more: false, total: -1 };
    }
    reply(job, itemsMessages(req, shown));
  }

  // One page of recipes, books or keywords from Tandoor, given what the path needs to know.
  function fetchPage(extra) {
    var path = tandoor.listPath(kind, id, page, query, { today: today, filterId: extra.filterId });
    jobGet(job, acct, path, function (err, answer) {
      if (err) {
        deliver(err, null);
        return;
      }
      var result = tandoor.parseList(kind, answer, { page: page, parentId: id, parentName: extra.parentName });
      learn(result.learned);
      deliver(null, result);
    });
  }

  attempt(job, function () {
    switch (kind) {
      case KIND.PLAN:
        loadPlan(job, acct, page, today, deliver);
        break;
      case KIND.RECENT:
      case KIND.ALL:
      case KIND.BOOKS:
      case KIND.KEYWORD:
      case KIND.SEARCH:
        fetchPage({});
        break;
      case KIND.BOOK:
        loadFilterId(job, acct, id, function (err, filterId) {
          if (err) {
            replyError(job, err);
            return;
          }
          fetchPage({ filterId: filterId });
        });
        break;
      case KIND.KEYWORDS:
        if (id === 0 || page > 1) {
          fetchPage({});
          break;
        }
        loadKeywordName(job, acct, id, function (err, name) {
          if (err) {
            replyError(job, err);
            return;
          }
          fetchPage({ parentName: name });
        });
        break;
      default:
        replyError(job, tandoor.errorFor(400));
    }
  });
}

// Recipes

function onRecipe(payload) {
  var req = tandoor.toId(payload.Req);
  var id = tandoor.toId(payload.Id);
  var job = startJob(req, 'browse');
  var acct = account();
  if (!acct) {
    replyError(job, tandoor.notSetUp());
    return;
  }

  function show(recipeId) {
    jobGet(job, acct, '/api/recipe/' + recipeId + '/', function (err, detail) {
      if (err) {
        replyError(job, err);
        return;
      }
      reply(job, recipeMessages(req, tandoor.parseRecipe(detail), recipeId));
    });
  }

  if (id > 0) {
    attempt(job, function () {
      show(id);
    });
    return;
  }
  // Surprise me: one random recipe, then its detail.
  attempt(job, function () {
    jobGet(job, acct, '/api/recipe/?random=true&page_size=1', function (err, answer) {
      if (err) {
        replyError(job, err);
        return;
      }
      var first = tandoor.isObject(answer) && Array.isArray(answer.results) ? answer.results[0] : null;
      var randomId = tandoor.isObject(first) ? tandoor.toId(first.id) : 0;
      if (randomId === 0) {
        replyError(job, tandoor.noRecipes());
        return;
      }
      show(randomId);
    });
  });
}

// Logging a cook
function onCooked(payload) {
  var req = tandoor.toId(payload.Req);
  var id = tandoor.toId(payload.Id);
  var servings = Number(payload.Servings) / 100;
  var acct = account();

  function answer(err) {
    enqueue([{
      Cmd: CMD_RESULT,
      Req: req,
      State: err ? err.code : 0,
      Text: err ? err.text : tandoor.TEXT.logged
    }]);
  }

  if (!acct) {
    answer(tandoor.notSetUp());
    return;
  }
  if (id === 0) {
    answer(tandoor.errorFor(404));
    return;
  }
  var body = { recipe: id };
  if (servings > 0) body.servings = Math.round(servings * 100) / 100;
  http({
    method: 'POST',
    server: acct.server,
    token: acct.token,
    path: '/api/cook-log/',
    body: body,
    timeout: REQUEST_TIMEOUT_MS,
    context: 'write'
  }, answer);
}

// Shopping list. The phone keeps a copy of the list (localStorage `shopping`), so the watch can show
// it while Tandoor is out of reach, and a queue of the checks Tandoor hasn't confirmed yet
// (`shoppingQueue`), sent again until Tandoor takes or refuses them. Other changes need Tandoor to
// answer.

var shop = null; // the copy, as shopping.cleanCopy describes it; loaded on first use
var shopOffline = false; // the copy came from localStorage because Tandoor was out of reach
var shopLists = []; // the last two lists sent to the watch: { id, rows, recipes }
var shopSeq = Date.now() % 100000000; // list numbers, different from those of an earlier run
var syncWaiting = null; // callbacks of the flush in progress
var syncTimer = null;
var syncShown = false; // the watch knows that checks wait to sync

function shopCopy() {
  if (!shop) {
    var raw = null;
    try {
      raw = JSON.parse(readItem('shopping') || 'null');
    } catch (_e) {
      raw = null;
    }
    shop = shopping.cleanCopy(raw);
  }
  return shop;
}

function saveShop(copy) {
  shop = copy;
  writeItem('shopping', JSON.stringify(copy));
}

function loadQueue() {
  try {
    return shopping.cleanQueue(JSON.parse(readItem('shoppingQueue') || '[]'));
  } catch (_e) {
    return [];
  }
}

function saveQueue(queue) {
  if (queue.length === 0) {
    removeItem('shoppingQueue');
  } else {
    writeItem('shoppingQueue', JSON.stringify(queue));
  }
}

function loadShopPrefs() {
  try {
    return shopping.cleanPrefs(JSON.parse(readItem('shoppingPrefs') || 'null'));
  } catch (_e) {
    return shopping.cleanPrefs(null);
  }
}

// Another server: its list and its queued checks are not this one's.
function forgetShopping() {
  shop = null;
  shopLists = [];
  removeItem('shopping');
  removeItem('shoppingQueue');
  removeItem('shoppingPrefs');
}

function write(acct, method, path, body, callback) {
  http({
    method: method,
    server: acct.server,
    token: acct.token,
    path: path,
    body: body,
    timeout: REQUEST_TIMEOUT_MS,
    context: 'write'
  }, callback);
}

// Runs the requests at once; callback(err) gets the first failure. A 404 on DELETE means the
// entry is gone already.
function writeAll(acct, requests, callback) {
  var left = requests.length;
  var failure = null;
  if (left === 0) {
    callback(null);
    return;
  }
  requests.forEach(function (r) {
    write(acct, r.method, r.path, r.body || null, function (err) {
      if (err && !(r.method === 'DELETE' && err.status === 404) && !failure) failure = err;
      left--;
      if (left === 0) callback(failure);
    });
  });
}

function entryPath(id) {
  return '/api/shopping-list-entry/' + id + '/';
}

// Out of reach or overloaded, rather than refusing.
function retryable(err) {
  return err.status === 0 || err.status === -1 || err.status === 429 || err.status >= 500;
}

// Sends the queued checks, oldest first. Network trouble keeps a check queued; a refusal drops it.
// callback({ pending, refused }), where refused is the error of a dropped check.
function flushQueue(acct, callback) {
  if (syncWaiting) {
    syncWaiting.push(callback);
    return;
  }
  syncWaiting = [callback];
  var refused = null;

  function finish() {
    var waiting = syncWaiting;
    syncWaiting = null;
    var result = { pending: loadQueue().length > 0, refused: refused };
    waiting.forEach(function (cb) {
      cb(result);
    });
  }

  function next() {
    var queue = loadQueue();
    if (queue.length === 0) {
      finish();
      return;
    }
    var op = queue[0];
    write(acct, 'POST', '/api/shopping-list-entry/bulk/', { ids: op.ids, checked: op.checked }, function (err) {
      if (err && retryable(err)) {
        finish();
        return;
      }
      if (err) refused = err;
      // Checks made meanwhile were added at the end.
      var now = loadQueue();
      if (now.length > 0 && now[0].at === op.at && now[0].checked === op.checked) now.shift();
      saveQueue(now);
      next();
    });
  }
  next();
}

// Tells the shopping window how syncing goes: a refused check (it shows the error and loads the
// list again), checks still waiting, or none left. While checks wait, tries again now and then.
function reportSync(result) {
  if (result.refused) {
    var copy = shopCopy();
    if (copy) {
      copy.stale = true;
      saveShop(copy);
    }
    enqueue([{
      Cmd: CMD_SHOP_SYNC,
      State: result.refused.code || tandoor.ERR.SERVER,
      Text: result.refused.text,
      Flags: result.pending ? 1 : 0
    }]);
    syncShown = result.pending;
  } else if (result.pending !== syncShown) {
    enqueue([{ Cmd: CMD_SHOP_SYNC, State: 0, Text: '', Flags: result.pending ? 1 : 0 }]);
    syncShown = result.pending;
  }
  clearTimeout(syncTimer);
  syncTimer = null;
  if (result.pending) {
    syncTimer = setTimeout(function () {
      syncTimer = null;
      var acct = account();
      if (acct) flushQueue(acct, reportSync);
    }, SYNC_RETRY_MS);
  }
}

// Every page of the entries; callback(err, answers).
function loadEntryPages(job, acct, callback) {
  var answers = [];
  function load(page) {
    jobGet(job, acct, shopping.entriesPath(page), function (err, answer) {
      if (err) {
        callback(err, null);
        return;
      }
      answers.push(answer);
      if (tandoor.isObject(answer) && answer.next && page < shopping.ENTRY_PAGES) {
        load(page + 1);
        return;
      }
      callback(null, answers);
    });
  }
  load(1);
}

// The list from Tandoor, with the stores, lists and categories and the "Shop later" delay. Those
// keep their last value when their request fails; the entries can't. callback(err, copy).
function fetchShopping(job, acct, callback) {
  var old = shopCopy();
  var parts = {
    stores: { path: '/api/supermarket/?page_size=50', parse: shopping.parseStores, keep: old ? old.stores : [] },
    lists: { path: '/api/shopping-list/?page_size=50', parse: shopping.parseLists, keep: old ? old.lists : [] },
    categories: {
      path: '/api/supermarket-category/?page_size=200',
      parse: shopping.parseCategories,
      keep: old ? old.categories : []
    },
    delay: { path: '/api/user-preference/', parse: shopping.parseDelay, keep: old ? old.delay : shopping.DEFAULT_DELAY }
  };
  var names = Object.keys(parts);
  var left = names.length + 1;
  var values = {};
  var entriesErr = null;
  var answers = null;

  function done() {
    left--;
    if (left > 0) return;
    if (entriesErr) {
      callback(entriesErr, null);
      return;
    }
    // Checks still queued stay checked: Tandoor doesn't know them yet.
    var entries = shopping.applyQueue(shopping.parseEntries(answers), loadQueue());
    var copy = shopping.makeCopy(Date.now(), entries, values.stores, values.lists, values.categories, values.delay);
    saveShop(copy);
    callback(null, copy);
  }

  names.forEach(function (name) {
    var part = parts[name];
    jobGet(job, acct, part.path, function (err, answer) {
      values[name] = err ? part.keep : part.parse(answer);
      done();
    });
  });
  loadEntryPages(job, acct, function (err, loaded) {
    entriesErr = err;
    answers = loaded;
    done();
  });
}

function sendShopping(job, copy) {
  var prefs = loadShopPrefs();
  var built = shopping.build(copy.entries, {
    now: Date.now(),
    today: tandoor.isoDate(new Date()),
    stores: copy.stores,
    lists: copy.lists,
    categories: copy.categories,
    store: prefs.store,
    filter: prefs.filter
  });
  shopSeq = (shopSeq % 2000000000) + 1;
  shopLists = [{ id: shopSeq, rows: built.rows, recipes: built.recipes }].concat(shopLists.slice(0, 1));
  syncShown = loadQueue().length > 0;
  var flags = (shopOffline ? SHOP_OFFLINE : 0) | (syncShown ? SHOP_UNSYNCED : 0);
  var chunks = tandoor.packRecords(built.records);
  if (chunks.length === 0) chunks = [{ start: 0, count: 0, data: '' }];
  var id = shopSeq;
  reply(job, chunks.map(function (chunk, i) {
    return {
      Cmd: CMD_SHOP,
      Req: job.req,
      Id: id,
      Data: chunk.data,
      Done: i === chunks.length - 1 ? 1 : 0,
      Flags: flags,
      Time1: Math.floor(copy.at / 1000)
    };
  }));
}

function onShopping(payload) {
  var req = tandoor.toId(payload.Req);
  var fromCopy = (tandoor.toId(payload.Flags) & SHOP_FROM_COPY) !== 0;
  var job = startJob(req, 'shop');
  var acct = account();
  if (!acct) {
    replyError(job, tandoor.notSetUp());
    return;
  }
  var copy = shopCopy();
  if (fromCopy && copy && !copy.stale) {
    attempt(job, function () {
      sendShopping(job, copy);
    });
    return;
  }
  // Queued checks go first, so the list Tandoor sends has them.
  flushQueue(acct, function (sync) {
    if (job.cancelled) return;
    reportSync(sync);
    attempt(job, function () {
      fetchShopping(job, acct, function (err, fresh) {
        var saved = shopCopy();
        if (!err) {
          shopOffline = false;
          sendShopping(job, fresh);
        } else if (saved && retryable(err)) {
          shopOffline = true;
          sendShopping(job, saved);
        } else {
          replyError(job, err);
        }
      });
    });
  });
}

function findShopList(id) {
  for (var i = 0; i < shopLists.length; i++) {
    if (shopLists[i].id === id) return shopLists[i];
  }
  return null;
}

function findCategory(categories, id) {
  for (var i = 0; i < categories.length; i++) {
    if (categories[i].id === id) return categories[i];
  }
  return null;
}

// One change to the list. A check is queued and answered at once; the others wait for Tandoor.
function onShopAct(payload) {
  var req = tandoor.toId(payload.Req);
  var act = tandoor.toId(payload.Kind);
  var value = Math.round(tandoor.toNumber(payload.Value));
  var ACT = shopping.ACT;
  var acct = account();

  function answer(err) {
    enqueue([{ Cmd: CMD_RESULT, Req: req, State: err ? err.code || tandoor.ERR.SERVER : 0, Text: err ? err.text : '' }]);
  }

  if (!acct) {
    answer(tandoor.notSetUp());
    return;
  }
  if (act === ACT.STORE || act === ACT.FILTER) {
    var prefs = loadShopPrefs();
    if (act === ACT.STORE) {
      prefs.store = tandoor.toId(value);
    } else {
      prefs.filter = value;
    }
    writeItem('shoppingPrefs', JSON.stringify(shopping.cleanPrefs(prefs)));
    answer(null);
    return;
  }

  var copy = shopCopy();
  var list = findShopList(tandoor.toId(payload.Id));
  var index = Math.floor(tandoor.toNumber(payload.Index));
  var forRecipe = act === ACT.SERVINGS || act === ACT.REMOVE;
  var target = list ? (forRecipe ? list.recipes : list.rows)[index] : null;
  if (!copy || !target) {
    answer(shopping.stale());
    return;
  }
  var ids = forRecipe ? [] : target.ids;

  // Once Tandoor took the change, the same change to the copy.
  function saved(change) {
    return function (err) {
      var current = shopCopy();
      if (!err && current) {
        change(current);
        saveShop(current);
      }
      answer(err);
    };
  }

  switch (act) {
    case ACT.CHECK:
    case ACT.UNCHECK: {
      var checked = act === ACT.CHECK;
      var at = Date.now();
      shopping.setChecked(copy.entries, ids, checked, at);
      saveShop(copy);
      var queue = loadQueue();
      queue.push({ ids: ids, checked: checked, at: at });
      saveQueue(queue);
      answer(null);
      flushQueue(acct, reportSync);
      return;
    }
    case ACT.LATER:
    case ACT.NOW: {
      var until = act === ACT.LATER ? Date.now() + copy.delay * 3600000 : 0;
      var body = { delay_until: until ? new Date(until).toISOString() : null };
      writeAll(acct, ids.map(function (id) {
        return { method: 'PATCH', path: entryPath(id), body: body };
      }), saved(function (c) {
        shopping.setDelay(c.entries, ids, until);
      }));
      return;
    }
    case ACT.DELETE:
      writeAll(acct, ids.map(function (id) {
        return { method: 'DELETE', path: entryPath(id) };
      }), saved(function (c) {
        c.entries = shopping.withoutEntries(c.entries, ids);
      }));
      return;
    case ACT.IGNORE:
      write(acct, 'PUT', '/api/food/batch_update/', { foods: [target.food], ignore_shopping: true }, function (err) {
        if (err) {
          answer(err);
          return;
        }
        write(acct, 'POST', '/api/shopping-list-entry/bulk/', { ids: ids, checked: true }, saved(function (c) {
          shopping.setChecked(c.entries, ids, true, Date.now());
        }));
      });
      return;
    case ACT.CATEGORY: {
      var category = findCategory(copy.categories, tandoor.toId(value));
      if (!category) {
        answer(shopping.stale());
        return;
      }
      write(acct, 'PUT', '/api/food/batch_update/', { foods: [target.food], category: category.id }, saved(function (c) {
        shopping.setCategory(c.entries, target.food, { id: category.id, name: category.name });
      }));
      return;
    }
    case ACT.LIST: {
      var listId = tandoor.toId(value);
      var bulk = listId ? { ids: ids, shopping_lists_set: [listId] } : { ids: ids, shopping_lists_remove_all: true };
      write(acct, 'POST', '/api/shopping-list-entry/bulk/', bulk, saved(function (c) {
        shopping.setLists(c.entries, ids, listId ? [listId] : []);
      }));
      return;
    }
    case ACT.SERVINGS:
      if (value <= 0) {
        answer(tandoor.errorFor(400, 'write'));
        return;
      }
      // Tandoor scales the recipe's entries; the copy can't, so the next list comes from Tandoor.
      write(acct, 'PATCH', '/api/shopping-list-recipe/' + target.id + '/', { servings: value / 100 }, saved(function (c) {
        c.stale = true;
      }));
      return;
    case ACT.REMOVE: {
      var removed = saved(function (c) {
        c.entries = shopping.withoutRecipe(c.entries, target.id);
      });
      write(acct, 'DELETE', '/api/shopping-list-recipe/' + target.id + '/', null, function (err) {
        removed(err && err.status === 404 ? null : err);
      });
      return;
    }
    default:
      answer(tandoor.errorFor(400, 'write'));
  }
}

// Settings page. Requests from src/config.html, answered through e.respond.

// Whether the watch can play the timer sound; when the phone app can't say, the setting stays.
function watchSpeaker() {
  try {
    var info = Pebble.getActiveWatchInfo();
    return tandoor.watchHasSpeaker(info && info.platform);
  } catch (_e) {
    return true;
  }
}

function pageStatus() {
  return {
    ok: true,
    server: savedServer(),
    hasToken: readItem('token').trim() !== '',
    settings: loadSettings(),
    speaker: watchSpeaker()
  };
}

// Whatever changed what the watch may do: new state for the watch, and nothing stale in flight.
function accountChanged() {
  resetCaches();
  cancelJobs();
  enqueue(statusMessages());
}

var PAGE = Object.create(null);

PAGE.status = function (_message, respond) {
  respond(pageStatus());
};

// Tests the server with the token, then saves server, token and settings.
PAGE.save = function (message, respond) {
  var server = tandoor.normalizeServer(message.server);
  if (server === '') {
    respond({ ok: false, message: 'Enter the address you open Tandoor at, like https://tandoor.example.com.' });
    return;
  }
  var token = String(message.token === null || message.token === undefined ? '' : message.token)
    .trim()
    .replace(/^(?:bearer|token)\s+/i, '');
  if (token === '') {
    // An empty field keeps the saved token, but only for the server it belongs to: it must not
    // go to a different host the user just typed.
    if (readItem('token').trim() === '') {
      respond({ ok: false, message: 'Paste an API token. The help above says where to create one.' });
      return;
    }
    if (!tandoor.sameHost(server, savedServer())) {
      respond({ ok: false, message: 'Paste the API token for this server. The saved token belongs to ' + tandoor.hostOf(savedServer()) + '.' });
      return;
    }
    token = readItem('token').trim();
  }
  var settings = message.settings === undefined ? loadSettings() : tandoor.cleanSettings(message.settings);
  http({
    method: 'GET',
    server: server,
    token: token,
    path: '/api/recipe/?page_size=1',
    timeout: REQUEST_TIMEOUT_MS,
    context: 'save'
  }, function (err, data) {
    if (err) {
      respond({ ok: false, message: err.text });
      return;
    }
    if (!tandoor.isObject(data) || typeof data.count !== 'number') {
      respond({ ok: false, message: tandoor.errorFor(-1, 'save').text });
      return;
    }
    var sameServer = tandoor.sameHost(server, savedServer());
    var stored = writeItem('server', server) && writeItem('token', token) && writeItem('settings', JSON.stringify(settings));
    if (!stored) {
      respond({ ok: false, message: 'The phone could not save these settings. Try again.' });
      return;
    }
    if (!sameServer) forgetShopping();
    accountChanged();
    respond({ ok: true, message: tandoor.connectedMessage(data.count), count: data.count, server: server });
  });
};

// Forgets the token; the server address stays so the page can fill it in again.
PAGE.signout = function (_message, respond) {
  removeItem('token');
  accountChanged();
  respond({ ok: true });
};

Pebble.addEventListener('configmessage', function (e) {
  var message = tandoor.isObject(e.data) ? e.data : {};
  var handler = typeof message.type === 'string' ? PAGE[message.type] : null;
  if (!handler) {
    e.respond({ ok: false, message: 'Unknown request.' });
    return;
  }
  try {
    handler(message, function (result) {
      e.respond(result);
    });
  } catch (err) {
    console.log('Settings request failed: ' + err);
    e.respond({ ok: false, message: 'That didn\u2019t work. Try again.' });
  }
});

// The watch holds its messages until this arrives, or for 6 seconds (Pebble's "waiting for PebbleKit JS" rule).
Pebble.addEventListener('ready', function () {
  enqueue([{ Cmd: CMD_READY }]);
  // Checks from the last time the app ran may still wait.
  var acct = account();
  if (acct && loadQueue().length > 0) flushQueue(acct, reportSync);
});

Pebble.addEventListener('appmessage', function (e) {
  var payload = e.payload || {};
  try {
    switch (payload.Cmd) {
      case CMD_HELLO:
        enqueue(statusMessages());
        break;
      case CMD_LIST:
        onList(payload);
        break;
      case CMD_RECIPE:
        onRecipe(payload);
        break;
      case CMD_COOKED:
        onCooked(payload);
        break;
      case CMD_SHOPPING:
        onShopping(payload);
        break;
      case CMD_SHOP_ACT:
        onShopAct(payload);
        break;
      default:
        console.log('Unknown command from the watch: ' + payload.Cmd);
    }
  } catch (err) {
    console.log('Command ' + payload.Cmd + ' failed: ' + err);
  }
});
