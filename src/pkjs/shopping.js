// The shopping list without Pebble or XHR: Tandoor's entries trimmed to the phone's copy, the
// checks that wait to sync applied to them, and the sections, rows and records the watch shows.
// index.js does the requests and keeps the copy; test/shopping.test.cjs tests this file.
//
// webpack 1 bundles it, so ES2015 only, as in tandoor.js.

var tandoor = require('./tandoor');

var asArray = tandoor.asArray;
var clamp = tandoor.clamp;
var cleanLine = tandoor.cleanLine;
var isObject = tandoor.isObject;
var toId = tandoor.toId;
var toNumber = tandoor.toNumber;

// Shared with the watch (src/c/shop.h) and docs/design.md.
var SECTION = { BUY: 0, LATER: 1, DONE: 2 };
var ROW_CHECKED = 1;
var ROW_LATER = 2;
var ACT = {
  CHECK: 1,
  UNCHECK: 2,
  LATER: 3,
  NOW: 4,
  DELETE: 5,
  IGNORE: 6,
  CATEGORY: 7,
  LIST: 8,
  SERVINGS: 9,
  REMOVE: 10,
  STORE: 11,
  FILTER: 12
};
// The list filter: every entry, or the entries on no list; any other value is a list id.
var FILTER_ALL = 0;
var FILTER_NONE = -1;

// Bytes of content (docs/design.md, Limits), and how many of each the watch takes.
var LIMIT = {
  food: 47,
  amount: 31,
  info: 47,
  section: 31,
  option: 31,
  recipe: 63,
  rows: 200,
  done: 30,
  recipes: 30,
  categories: 40,
  stores: 10,
  lists: 10
};
// Tandoor answers at most 1000 entries, and 200 a page.
var ENTRY_PAGES = 5;
var PAGE_SIZE = 200;
var MAX_AMOUNT = 2000000;
var MAX_SERVINGS = 99;
// Tandoor's default for "Shop later", in hours.
var DEFAULT_DELAY = 4;
var COPY_VERSION = 1;

var DOT = ' \u00b7 ';
var STALE_TEXT = 'The shopping list changed. Try again.';

// Values -------------------------------------------------------------------------------------------

// Milliseconds since the epoch from Tandoor's ISO 8601 times, which carry microseconds that some
// phone engines refuse; 0 for none. A time without a zone is local.
function parseTime(value) {
  var m = /^(\d{4})-(\d{2})-(\d{2})(?:[T ](\d{2}):(\d{2})(?::(\d{2})(?:[.,](\d+))?)?)?\s*(Z|[+-]\d{2}:?\d{2})?$/i.exec(
    String(value === null || value === undefined ? '' : value).trim()
  );
  if (!m) return 0;
  var ms = m[7] ? Math.floor(Number('0.' + m[7]) * 1000) : 0;
  var parts = [+m[1], +m[2] - 1, +m[3], +(m[4] || 0), +(m[5] || 0), +(m[6] || 0), ms];
  if (!m[8]) return new Date(parts[0], parts[1], parts[2], parts[3], parts[4], parts[5], parts[6]).getTime();
  var utc = Date.UTC(parts[0], parts[1], parts[2], parts[3], parts[4], parts[5], parts[6]);
  if (m[8].toUpperCase() === 'Z') return utc;
  var zone = /([+-])(\d{2}):?(\d{2})/.exec(m[8]);
  var offset = (+zone[2] * 60 + +zone[3]) * 60000;
  return zone[1] === '+' ? utc - offset : utc + offset;
}

function idsOf(value) {
  var out = [];
  asArray(value).forEach(function (item) {
    var id = toId(isObject(item) ? item.id : item);
    if (id > 0 && out.indexOf(id) === -1) out.push(id);
  });
  return out;
}

function byId(a, b) {
  return a.id - b.id;
}

function byName(a, b) {
  var x = a.name.toLowerCase();
  var y = b.name.toLowerCase();
  if (x !== y) return x < y ? -1 : 1;
  return a.id - b.id;
}

// Kitchen fractions within 0.02, as the watch shows recipe amounts (ui_format_amount in ui.c).
var FRACTIONS = [
  [125, '1/8'],
  [250, '\u00bc'],
  [333, '1/3'],
  [500, '\u00bd'],
  [667, '2/3'],
  [750, '\u00be']
];

// "2", "1½", "1 1/3", "0.05", "2.4", "250".
function formatAmount(value) {
  var milli = Math.max(0, Math.round(toNumber(value) * 1000));
  var whole = Math.floor(milli / 1000);
  var rest = milli % 1000;
  if (whole >= 10 || rest <= 20 || rest >= 980) return String(Math.floor((milli + 500) / 1000));
  for (var i = 0; i < FRACTIONS.length; i++) {
    if (Math.abs(rest - FRACTIONS[i][0]) <= 20) {
      var text = FRACTIONS[i][1];
      if (whole === 0) return text;
      return text.length > 1 ? whole + ' ' + text : whole + text;
    }
  }
  if (whole === 0 && rest < 100) {
    var hundredths = Math.floor((rest + 5) / 10);
    return '0.' + (hundredths < 10 ? '0' : '') + hundredths;
  }
  var tenths = Math.floor((rest + 50) / 100);
  if (tenths === 10) return String(whole + 1);
  return tenths === 0 ? String(whole) : whole + '.' + tenths;
}

// Tandoor's JSON ---------------------------------------------------------------------------------

function pageResults(answer) {
  if (Array.isArray(answer)) return answer;
  return isObject(answer) ? asArray(answer.results) : [];
}

function trimCategory(raw) {
  if (!isObject(raw) || toId(raw.id) === 0) return null;
  return { id: toId(raw.id), name: cleanLine(raw.name, LIMIT.option) || 'Category ' + toId(raw.id) };
}

// The recipe or meal plan entry that put an entry on the list (Tandoor's ShoppingListRecipe).
function trimListRecipe(data, fallbackId) {
  var d = isObject(data) ? data : {};
  var id = toId(d.id) || toId(fallbackId);
  if (id === 0) return null;
  var overview = isObject(d.recipe_data) ? d.recipe_data : {};
  var plan = isObject(d.meal_plan_data) ? d.meal_plan_data : {};
  var planRecipe = isObject(plan.recipe) ? plan.recipe : {};
  var mealType = isObject(plan.meal_type) ? plan.meal_type : {};
  var from = String(plan.from_date || '');
  return {
    id: id,
    recipeId: toId(d.recipe) || toId(overview.id) || toId(planRecipe.id),
    name:
      cleanLine(overview.name, LIMIT.recipe) ||
      cleanLine(d.name, LIMIT.recipe) ||
      cleanLine(planRecipe.name || plan.recipe_name || plan.title, LIMIT.recipe) ||
      'Recipe',
    servings: clamp(toNumber(d.servings), 0, MAX_SERVINGS),
    day: /^\d{4}-\d{2}-\d{2}/.test(from) ? from.slice(0, 10) : '',
    meal: cleanLine(plan.meal_type_name || mealType.name, LIMIT.info)
  };
}

// One shopping list entry, with what the watch shows and the phone needs to change it; null when
// it isn't one.
function trimEntry(raw) {
  if (!isObject(raw) || toId(raw.id) === 0) return null;
  var food = isObject(raw.food) ? raw.food : null;
  if (!food || toId(food.id) === 0) return null;
  var unit = isObject(raw.unit) && toId(raw.unit.id) > 0 ? raw.unit : null;
  return {
    id: toId(raw.id),
    checked: raw.checked === true,
    completed: parseTime(raw.completed_at),
    delay: parseTime(raw.delay_until),
    amount: clamp(toNumber(raw.amount), 0, MAX_AMOUNT),
    food: {
      id: toId(food.id),
      name: cleanLine(food.name, LIMIT.food) || 'Food ' + toId(food.id),
      plural: cleanLine(food.plural_name, LIMIT.food),
      category: trimCategory(food.supermarket_category)
    },
    unit: unit
      ? { id: toId(unit.id), name: cleanLine(unit.name, LIMIT.amount), plural: cleanLine(unit.plural_name, LIMIT.amount) }
      : null,
    lists: idsOf(raw.shopping_lists),
    recipe: trimListRecipe(raw.list_recipe_data, raw.list_recipe)
  };
}

// Entries from all the pages of GET /api/shopping-list-entry/, each once.
function parseEntries(pages) {
  var seen = {};
  var out = [];
  asArray(pages).forEach(function (answer) {
    pageResults(answer).forEach(function (raw) {
      var entry = trimEntry(raw);
      if (entry && !seen[entry.id]) {
        seen[entry.id] = true;
        out.push(entry);
      }
    });
  });
  return out.sort(byId);
}

// Supermarkets with their categories in aisle order.
function parseStores(answer) {
  return pageResults(answer)
    .filter(function (s) {
      return isObject(s) && toId(s.id) > 0;
    })
    .slice(0, LIMIT.stores)
    .map(function (s) {
      var relations = asArray(s.category_to_supermarket)
        .filter(isObject)
        .slice()
        .sort(function (a, b) {
          return toNumber(a.order) - toNumber(b.order) || toId(a.id) - toId(b.id);
        });
      return {
        id: toId(s.id),
        name: cleanLine(s.name, LIMIT.option) || 'Store ' + toId(s.id),
        categories: idsOf(
          relations.map(function (r) {
            return r.category;
          })
        )
      };
    });
}

function parseNamed(answer, max, fallback) {
  return pageResults(answer)
    .filter(function (item) {
      return isObject(item) && toId(item.id) > 0;
    })
    .slice(0, max)
    .map(function (item) {
      return { id: toId(item.id), name: cleanLine(item.name, LIMIT.option) || fallback + ' ' + toId(item.id) };
    });
}

function parseLists(answer) {
  return parseNamed(answer, LIMIT.lists, 'List');
}

function parseCategories(answer) {
  return parseNamed(answer, 200, 'Category').sort(byName);
}

// Hours "Shop later" postpones by: the user's default_delay.
function parseDelay(answer) {
  var pref = Array.isArray(answer) ? answer[0] : answer;
  var hours = isObject(pref) ? toNumber(pref.default_delay) : 0;
  return hours > 0 ? hours : DEFAULT_DELAY;
}

// The phone's copy -------------------------------------------------------------------------------

function cleanPrefs(raw) {
  var r = isObject(raw) ? raw : {};
  var filter = Math.round(toNumber(r.filter));
  return { store: toId(r.store), filter: filter === FILTER_NONE ? FILTER_NONE : Math.max(0, filter) };
}

// Checks made on the watch that Tandoor hasn't confirmed yet, oldest first.
function cleanQueue(raw) {
  return asArray(raw)
    .filter(function (op) {
      return isObject(op) && idsOf(op.ids).length > 0;
    })
    .map(function (op) {
      return { ids: idsOf(op.ids), checked: op.checked === true, at: Math.max(0, toNumber(op.at)) };
    });
}

// The copy as localStorage keeps it, or null when it is missing or from another version.
function cleanCopy(raw) {
  if (!isObject(raw) || raw.v !== COPY_VERSION || !Array.isArray(raw.entries)) return null;
  return {
    v: COPY_VERSION,
    at: Math.max(0, toNumber(raw.at)),
    entries: raw.entries.filter(function (e) {
      return isObject(e) && toId(e.id) > 0 && isObject(e.food);
    }),
    stores: asArray(raw.stores),
    lists: asArray(raw.lists),
    categories: asArray(raw.categories),
    delay: toNumber(raw.delay) > 0 ? toNumber(raw.delay) : DEFAULT_DELAY,
    stale: raw.stale === true
  };
}

function makeCopy(at, entries, stores, lists, categories, delay) {
  return {
    v: COPY_VERSION,
    at: at,
    entries: entries,
    stores: stores,
    lists: lists,
    categories: categories,
    delay: delay,
    stale: false
  };
}

function hasId(ids, id) {
  return ids.indexOf(id) !== -1;
}

function setChecked(entries, ids, checked, at) {
  entries.forEach(function (e) {
    if (hasId(ids, e.id)) {
      e.checked = checked;
      e.completed = checked ? at : 0;
    }
  });
}

function setDelay(entries, ids, until) {
  entries.forEach(function (e) {
    if (hasId(ids, e.id)) e.delay = until;
  });
}

function setCategory(entries, foodId, category) {
  entries.forEach(function (e) {
    if (e.food.id === foodId) e.food.category = category;
  });
}

function setLists(entries, ids, lists) {
  entries.forEach(function (e) {
    if (hasId(ids, e.id)) e.lists = lists.slice();
  });
}

function withoutEntries(entries, ids) {
  return entries.filter(function (e) {
    return !hasId(ids, e.id);
  });
}

function withoutRecipe(entries, listRecipeId) {
  return entries.filter(function (e) {
    return !(e.recipe && e.recipe.id === listRecipeId);
  });
}

function applyQueue(entries, queue) {
  cleanQueue(queue).forEach(function (op) {
    setChecked(entries, op.ids, op.checked, op.at);
  });
  return entries;
}

// The list the watch shows -----------------------------------------------------------------------

function sectionOf(entry, now) {
  if (entry.checked) return SECTION.DONE;
  return entry.delay > now ? SECTION.LATER : SECTION.BUY;
}

function inFilter(entry, filter) {
  if (filter === FILTER_ALL) return true;
  if (filter === FILTER_NONE) return entry.lists.length === 0;
  return hasId(entry.lists, filter);
}

function findById(items, id) {
  for (var i = 0; i < items.length; i++) {
    if (items[i].id === id) return items[i];
  }
  return null;
}

// Rows grouped by food, in the order their first entry was added.
function newGroup(key, name) {
  return { key: key, name: name, rows: [], byFood: {} };
}

function addToGroup(group, entry) {
  var row = group.byFood[entry.food.id];
  if (!row) {
    row = { food: entry.food, entries: [] };
    group.byFood[entry.food.id] = row;
    group.rows.push(row);
  }
  row.entries.push(entry);
}

// Amounts summed per unit, as Tandoor's list shows them: "500 g, 2 pieces". A single 1 without a
// unit says nothing ("Onion", not "1 Onion"). `many` picks the food's plural.
function amountOf(entries) {
  var groups = [];
  entries.forEach(function (e) {
    if (!(e.amount > 0)) return;
    var key = e.unit ? e.unit.id : 0;
    for (var i = 0; i < groups.length; i++) {
      if (groups[i].key === key) {
        groups[i].amount += e.amount;
        return;
      }
    }
    groups.push({ key: key, amount: e.amount, unit: e.unit });
  });
  var many = groups.length > 1 || (groups.length === 1 && groups[0].amount > 1);
  if (groups.length === 1 && !groups[0].unit && Math.abs(groups[0].amount - 1) < 1e-6) return { text: '', many: false };
  var text = groups
    .map(function (g) {
      var number = formatAmount(g.amount);
      var unit = g.unit ? (g.amount > 1 && g.unit.plural ? g.unit.plural : g.unit.name) : '';
      return unit ? number + ' ' + unit : number;
    })
    .join(', ');
  return { text: cleanLine(text, LIMIT.amount), many: many };
}

function recipesOf(entries) {
  var names = [];
  entries.forEach(function (e) {
    if (e.recipe && names.indexOf(e.recipe.name) === -1) names.push(e.recipe.name);
  });
  return cleanLine(names.join(', '), LIMIT.info);
}

function rowRecord(row, index, flags) {
  var amount = amountOf(row.entries);
  var until = 0;
  if (flags & ROW_LATER) {
    row.entries.forEach(function (e) {
      until = Math.max(until, Math.floor(e.delay / 1000));
    });
  }
  var name = amount.many && row.food.plural ? row.food.plural : row.food.name;
  return ['f', index, row.food.id, flags, until, name, amount.text, recipesOf(row.entries)];
}

function sectionTitle(name) {
  return cleanLine(String(name).toUpperCase(), LIMIT.section);
}

// Categories as Tandoor orders them: no category first, then the store's aisles, then the rest by name.
function orderCategories(groups, store) {
  var none = groups.none || null;
  var used = {};
  var out = none ? [none] : [];
  if (store) {
    store.categories.forEach(function (id) {
      var group = groups['c' + id];
      if (group && !used[group.key]) {
        used[group.key] = true;
        out.push(group);
      }
    });
  }
  var rest = Object.keys(groups)
    .map(function (key) {
      return groups[key];
    })
    .filter(function (group) {
      return group !== none && !used[group.key];
    })
    .sort(function (a, b) {
      var x = a.name.toLowerCase();
      var y = b.name.toLowerCase();
      if (x !== y) return x < y ? -1 : 1;
      return a.key < b.key ? -1 : 1;
    });
  return out.concat(rest);
}

function optionRecords(type, choices) {
  return choices.map(function (c) {
    return [type, c.id, cleanLine(c.name, LIMIT.option), c.selected ? 1 : 0];
  });
}

// The watch's list from the copy.
//   options: now (ms), today (YYYY-MM-DD), stores, lists, categories, store (id), filter
// Returns
//   records  for the Data fields of SHOP
//   rows     per row record: the entry ids it stands for and its food
//   recipes  per recipe record: the ShoppingListRecipe id
//   counts   rows per section kind
function build(entries, options) {
  var opts = options || {};
  var now = opts.now || Date.now();
  var today = opts.today || tandoor.isoDate(new Date(now));
  var stores = asArray(opts.stores);
  var lists = asArray(opts.lists);
  var categories = asArray(opts.categories);
  var store = findById(stores, toId(opts.store));
  var wanted = Math.round(toNumber(opts.filter));
  var filter = wanted === FILTER_NONE || findById(lists, wanted) ? wanted : FILTER_ALL;

  var buy = {};
  var later = newGroup('later', 'Later');
  var done = newGroup('done', 'Completed');
  var recipes = [];
  asArray(entries)
    .slice()
    .sort(byId)
    .forEach(function (e) {
      if (!inFilter(e, filter)) return;
      var section = sectionOf(e, now);
      if (section === SECTION.DONE) {
        addToGroup(done, e);
        return;
      }
      if (section === SECTION.LATER) {
        addToGroup(later, e);
      } else {
        var category = e.food.category;
        var key = category ? 'c' + category.id : 'none';
        if (!buy[key]) buy[key] = newGroup(key, category ? category.name : 'No category');
        addToGroup(buy[key], e);
      }
      if (e.recipe && !findById(recipes, e.recipe.id) && recipes.length < LIMIT.recipes) recipes.push(e.recipe);
    });

  function lastDone(row) {
    var at = 0;
    row.entries.forEach(function (e) {
      at = Math.max(at, e.completed);
    });
    return at;
  }
  done.rows = done.rows
    .slice()
    .sort(function (a, b) {
      return lastDone(b) - lastDone(a) || a.entries[0].id - b.entries[0].id;
    })
    .slice(0, LIMIT.done);

  var records = [];
  if (stores.length > 0) {
    records = records.concat(
      optionRecords(
        'm',
        [{ id: 0, name: 'Any store', selected: !store }].concat(
          stores.map(function (s) {
            return { id: s.id, name: s.name, selected: s === store };
          })
        )
      )
    );
  }
  if (lists.length > 0) {
    records = records.concat(
      optionRecords(
        'l',
        [{ id: FILTER_ALL, name: 'All lists', selected: filter === FILTER_ALL }]
          .concat(
            lists.map(function (l) {
              return { id: l.id, name: l.name, selected: filter === l.id };
            })
          )
          .concat([{ id: FILTER_NONE, name: 'No list', selected: filter === FILTER_NONE }])
      )
    );
  }
  categories
    .slice()
    .sort(byName)
    .slice(0, LIMIT.categories)
    .forEach(function (c) {
      records.push(['c', c.id, cleanLine(c.name, LIMIT.option)]);
    });

  var recipeRefs = recipes.map(function (r, i) {
    var info = [r.day ? tandoor.dayLabel(r.day, today) : '', r.meal].filter(Boolean).join(DOT);
    records.push(['r', i, r.recipeId, r.name, Math.round(r.servings * 100), cleanLine(info, LIMIT.info)]);
    return { id: r.id };
  });

  var rows = [];
  var counts = { buy: 0, later: 0, done: 0 };
  var sections = orderCategories(buy, store)
    .map(function (group) {
      return { kind: SECTION.BUY, title: group.name, rows: group.rows };
    })
    .concat([
      { kind: SECTION.LATER, title: later.name, rows: later.rows },
      { kind: SECTION.DONE, title: done.name, rows: done.rows }
    ]);
  sections.forEach(function (section) {
    var room = LIMIT.rows - rows.length;
    if (section.rows.length === 0 || room <= 0) return;
    var flags = section.kind === SECTION.DONE ? ROW_CHECKED : section.kind === SECTION.LATER ? ROW_LATER : 0;
    records.push(['s', section.kind, sectionTitle(section.title)]);
    section.rows.slice(0, room).forEach(function (row) {
      records.push(rowRecord(row, rows.length, flags));
      rows.push({
        food: row.food.id,
        ids: row.entries.map(function (e) {
          return e.id;
        })
      });
      if (section.kind === SECTION.BUY) counts.buy++;
      else if (section.kind === SECTION.LATER) counts.later++;
      else counts.done++;
    });
  });
  return { records: records, rows: rows, recipes: recipeRefs, counts: counts };
}

// Requests ---------------------------------------------------------------------------------------

function entriesPath(page) {
  return '/api/shopping-list-entry/?page_size=' + PAGE_SIZE + '&page=' + Math.max(1, Math.floor(toNumber(page)) || 1);
}

// When "Shop later" ends, as Tandoor's delay_until.
function delayUntil(now, hours) {
  return new Date(now + hours * 3600000).toISOString();
}

function stale() {
  return { code: tandoor.ERR.STALE, text: STALE_TEXT, status: 0 };
}

module.exports = {
  SECTION: SECTION,
  ROW_CHECKED: ROW_CHECKED,
  ROW_LATER: ROW_LATER,
  ACT: ACT,
  FILTER_ALL: FILTER_ALL,
  FILTER_NONE: FILTER_NONE,
  LIMIT: LIMIT,
  ENTRY_PAGES: ENTRY_PAGES,
  DEFAULT_DELAY: DEFAULT_DELAY,
  parseTime: parseTime,
  formatAmount: formatAmount,
  trimEntry: trimEntry,
  parseEntries: parseEntries,
  parseStores: parseStores,
  parseLists: parseLists,
  parseCategories: parseCategories,
  parseDelay: parseDelay,
  cleanPrefs: cleanPrefs,
  cleanQueue: cleanQueue,
  cleanCopy: cleanCopy,
  makeCopy: makeCopy,
  setChecked: setChecked,
  setDelay: setDelay,
  setCategory: setCategory,
  setLists: setLists,
  withoutEntries: withoutEntries,
  withoutRecipe: withoutRecipe,
  applyQueue: applyQueue,
  build: build,
  entriesPath: entriesPath,
  delayUntil: delayUntil,
  stale: stale
};
