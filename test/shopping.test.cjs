const test = require('node:test');
const assert = require('node:assert/strict');
const s = require('../src/pkjs/shopping.js');
const t = require('../src/pkjs/tandoor.js');

const { SECTION, ROW_CHECKED, ROW_LATER, LIMIT } = s;
const NOW = Date.UTC(2026, 11, 3, 12, 0, 0);
const TODAY = '2026-12-03';
const HOUR = 3600000;

// Tandoor's JSON for a shopping list entry, trimmed around the fields the app reads.

let nextId = 1;

function category(id, name) {
  return { id, name, description: null, open_data_slug: null };
}

function entry(food, o = {}) {
  const [name, plural] = food.split('|');
  const id = o.id || nextId++;
  return {
    id,
    list_recipe: o.recipe ? o.recipe.id : null,
    shopping_lists: (o.lists || []).map((l) => ({ id: l, name: 'List ' + l, description: '', color: null })),
    food: {
      id: o.foodId || 1000 + name.length * 7 + name.charCodeAt(0),
      name,
      plural_name: plural || null,
      supermarket_category: o.category || null,
      shopping_lists: [],
    },
    unit: o.unit ? { id: o.unit.length, name: o.unit.split('|')[0], plural_name: o.unit.split('|')[1] || null } : null,
    amount: o.amount === undefined ? 1 : o.amount,
    order: 0,
    checked: !!o.checked,
    ingredient: null,
    list_recipe_data: o.recipe || null,
    created_at: '2026-12-01T10:00:00.000000Z',
    updated_at: '2026-12-01T10:00:00.000000Z',
    completed_at: o.completed || null,
    delay_until: o.delay || null,
  };
}

function listRecipe(id, recipeId, name, o = {}) {
  return {
    id,
    name: '',
    recipe: recipeId,
    recipe_data: recipeId ? { id: recipeId, name } : null,
    meal_plan_data: o.plan || null,
    mealplan: o.plan ? o.plan.id : null,
    servings: o.servings || 2,
  };
}

function built(raw, options = {}) {
  return s.build(s.parseEntries([{ count: raw.length, next: null, results: raw }]), { now: NOW, today: TODAY, ...options });
}

// The sections and rows of a built list as [kind, title, [row names]].
function outline(result) {
  const out = [];
  for (const r of result.records) {
    if (r[0] === 's') out.push([r[1], r[2], []]);
    if (r[0] === 'f') out[out.length - 1][2].push(r[5]);
  }
  return out;
}

function rowsOf(result) {
  return result.records.filter((r) => r[0] === 'f');
}

const PRODUCE = category(1, 'Produce');
const DAIRY = category(3, 'Dairy & eggs');
const PANTRY = category(5, 'Pantry');

test('parseTime reads Tandoor times with microseconds and zones, and nothing else', () => {
  assert.equal(s.parseTime('2026-12-03T01:40:15.805459Z'), Date.UTC(2026, 11, 3, 1, 40, 15, 805));
  assert.equal(s.parseTime('2026-12-03T13:00:00+01:00'), Date.UTC(2026, 11, 3, 12, 0, 0));
  assert.equal(s.parseTime('2026-12-03T13:00:00-0530'), Date.UTC(2026, 11, 3, 18, 30, 0));
  assert.equal(s.parseTime('2026-12-03T13:00:00'), new Date(2026, 11, 3, 13, 0, 0).getTime());
  for (const bad of [null, undefined, '', 'soon', '1970', 42]) assert.equal(s.parseTime(bad), 0, String(bad));
});

test('formatAmount writes amounts as the watch writes recipe amounts', () => {
  const cases = [
    [1, '1'], [1.5, '1\u00bd'], [0.5, '\u00bd'], [0.75, '\u00be'], [0.333, '1/3'], [1.3333, '1 1/3'], [2.125, '2 1/8'],
    [0.15, '0.2'], [0.05, '0.05'], [2.4, '2.4'], [2.97, '3'], [12.4, '12'], [250, '250'], [0, '0'], [-3, '0'],
  ];
  for (const [value, text] of cases) assert.equal(s.formatAmount(value), text, String(value));
});

test('trimEntry keeps what the watch shows and the phone changes, and drops what it cannot use', () => {
  const plan = { id: 9, from_date: '2026-12-04T18:30:00+01:00', meal_type: { id: 3, name: 'Dinner' }, meal_type_name: 'Dinner', recipe: { id: 7, name: 'Pasta' } };
  const e = s.trimEntry(entry('tomato|tomatoes', {
    id: 4, foodId: 11, category: PRODUCE, unit: 'can|cans', amount: '2,5', lists: [3, 3, 5],
    recipe: listRecipe(8, 7, 'Pasta bake', { plan, servings: 3 }), delay: '2026-12-04T10:00:00Z',
  }));
  assert.deepEqual(e, {
    id: 4, checked: false, completed: 0, delay: Date.UTC(2026, 11, 4, 10), amount: 2.5,
    food: { id: 11, name: 'tomato', plural: 'tomatoes', category: { id: 1, name: 'Produce' } },
    unit: { id: 8, name: 'can', plural: 'cans' },
    lists: [3, 5],
    recipe: { id: 8, recipeId: 7, name: 'Pasta bake', servings: 3, day: '2026-12-04', meal: 'Dinner' },
  });
  assert.equal(s.trimEntry({ id: 3, food: null }), null);
  assert.equal(s.trimEntry({ id: 0, food: { id: 1, name: 'x' } }), null);
  assert.equal(s.trimEntry('entry'), null);
  // A list recipe without data still has its id, so removing it works.
  assert.deepEqual(s.trimEntry({ ...entry('salt'), list_recipe: 6, list_recipe_data: null }).recipe,
    { id: 6, recipeId: 0, name: 'Recipe', servings: 0, day: '', meal: '' });
});

test('a food is one row per section, its amounts summed per unit as Tandoor shows them', () => {
  const chili = listRecipe(1, 10, 'Chili');
  const curry = listRecipe(2, 11, 'Curry');
  const result = built([
    entry('garlic', { foodId: 1, category: PRODUCE, unit: 'clove|cloves', amount: 4, recipe: chili }),
    entry('onion|onions', { foodId: 2, category: PRODUCE, amount: 1, recipe: chili }),
    entry('garlic', { foodId: 1, category: PRODUCE, unit: 'clove|cloves', amount: 2, recipe: curry }),
    entry('onion|onions', { foodId: 2, category: PRODUCE, unit: 'g', amount: 500 }),
    entry('lemon|lemons', { foodId: 3, category: PRODUCE, amount: 1 }),
    entry('milk', { foodId: 4, category: DAIRY, unit: 'l', amount: 0 }),
  ]);
  // Dairy & eggs sorts before Produce.
  assert.deepEqual(rowsOf(result).map((r) => r.slice(5)), [
    ['milk', '', ''],
    ['garlic', '6 cloves', 'Chili, Curry'],
    ['onions', '1, 500 g', 'Chili'],
    ['lemon', '', ''],
  ]);
  assert.deepEqual(result.rows.map((r) => [r.food, r.ids.length]), [[4, 1], [1, 2], [2, 2], [3, 1]]);
});

test('categories come in Tandoor\u2019s order: none first, then the store\u2019s aisles, then the rest by name', () => {
  const raw = [
    entry('salt', { foodId: 1, category: PANTRY }),
    entry('milk', { foodId: 2, category: DAIRY }),
    entry('paper towels', { foodId: 3 }),
    entry('apples', { foodId: 4, category: PRODUCE }),
    entry('soap', { foodId: 5, category: category(7, 'household') }),
  ];
  const stores = [{ id: 1, name: 'Lidl', categories: [1, 5] }];
  assert.deepEqual(outline(built(raw, { stores })).map((sec) => sec[1]),
    ['NO CATEGORY', 'DAIRY & EGGS', 'HOUSEHOLD', 'PANTRY', 'PRODUCE']);
  assert.deepEqual(outline(built(raw, { stores, store: 1 })).map((sec) => sec[1]),
    ['NO CATEGORY', 'PRODUCE', 'PANTRY', 'DAIRY & EGGS', 'HOUSEHOLD']);
  // A store that no longer exists sorts like none.
  assert.deepEqual(outline(built(raw, { stores, store: 4 })), outline(built(raw, { stores })));
});

test('postponed entries go to Later until their time, checked ones to Completed, newest first', () => {
  const result = built([
    entry('candles', { category: PRODUCE, delay: new Date(NOW + 30 * HOUR).toISOString() }),
    entry('flour', { category: PANTRY, delay: new Date(NOW - HOUR).toISOString() }),
    entry('butter', { checked: true, completed: new Date(NOW - 2 * HOUR).toISOString() }),
    entry('eggs', { checked: true, completed: new Date(NOW - HOUR).toISOString() }),
  ]);
  assert.deepEqual(outline(result), [
    [SECTION.BUY, 'PANTRY', ['flour']],
    [SECTION.LATER, 'LATER', ['candles']],
    [SECTION.DONE, 'COMPLETED', ['eggs', 'butter']],
  ]);
  const rows = rowsOf(result);
  assert.deepEqual(rows.map((r) => [r[3], r[4]]), [[0, 0], [ROW_LATER, Math.floor((NOW + 30 * HOUR) / 1000)], [ROW_CHECKED, 0], [ROW_CHECKED, 0]]);
  assert.deepEqual(result.counts, { buy: 1, later: 1, done: 2 });
});

test('Completed keeps the most recent rows, and the whole list stops at the watch\u2019s row limit', () => {
  const done = [];
  for (let i = 0; i < LIMIT.done + 5; i++) {
    done.push(entry('done ' + i, { foodId: 5000 + i, checked: true, completed: new Date(NOW - i * HOUR).toISOString() }));
  }
  assert.deepEqual(outline(built(done))[0][2].slice(0, 2), ['done 0', 'done 1']);
  assert.equal(built(done).counts.done, LIMIT.done);

  const many = [];
  for (let i = 0; i < LIMIT.rows + 10; i++) many.push(entry('food ' + i, { foodId: 9000 + i }));
  many.push(entry('late', { foodId: 1, delay: new Date(NOW + HOUR).toISOString() }));
  const result = built(many);
  assert.equal(result.rows.length, LIMIT.rows);
  assert.deepEqual(outline(result).map((sec) => sec[0]), [SECTION.BUY]);
  assert.deepEqual(rowsOf(result).map((r) => r[1]), result.rows.map((_, i) => i));
});

test('the list filter follows Tandoor: a list, the entries on no list, or everything', () => {
  const raw = [entry('milk', { lists: [1] }), entry('candles', { lists: [2] }), entry('salt'), entry('cake', { lists: [1, 2] })];
  const lists = [{ id: 1, name: 'Weekly' }, { id: 2, name: 'Party' }];
  const names = (filter) => outline(built(raw, { lists, filter }))[0][2];
  assert.deepEqual(names(0), ['milk', 'candles', 'salt', 'cake']);
  assert.deepEqual(names(2), ['candles', 'cake']);
  assert.deepEqual(names(s.FILTER_NONE), ['salt']);
  assert.deepEqual(names(7), names(0));
  const options = built(raw, { lists, filter: 2 }).records.filter((r) => r[0] === 'l');
  assert.deepEqual(options, [['l', 0, 'All lists', 0], ['l', 1, 'Weekly', 0], ['l', 2, 'Party', 1], ['l', -1, 'No list', 0]]);
  assert.equal(built(raw).records.filter((r) => r[0] === 'l' || r[0] === 'm').length, 0);
});

test('recipes on the list come from what is left to buy, each once, with their meal plan day', () => {
  const plan = { id: 4, from_date: '2026-12-04T18:30:00Z', meal_type: { name: 'Dinner' } };
  const chili = listRecipe(1, 10, 'Chili', { plan, servings: 4 });
  const curry = listRecipe(2, 11, 'Curry', { servings: 1.5 });
  const old = listRecipe(3, 12, 'Soup');
  const result = built([
    entry('beans', { recipe: chili }),
    entry('rice', { recipe: curry, delay: new Date(NOW + HOUR).toISOString() }),
    entry('chili powder', { recipe: chili }),
    entry('leek', { recipe: old, checked: true, completed: new Date(NOW).toISOString() }),
  ]);
  assert.deepEqual(result.records.filter((r) => r[0] === 'r'), [
    ['r', 0, 10, 'Chili', 400, 'Tomorrow \u00b7 Dinner'],
    ['r', 1, 11, 'Curry', 150, ''],
  ]);
  assert.deepEqual(result.recipes, [{ id: 1 }, { id: 2 }]);
});

test('records fit the watch: fields within their limits, chunks within a message', () => {
  const long = 'Very long food name '.repeat(6);
  const result = built([
    entry(long, { unit: 'tablespoon heaped and levelled|tablespoons heaped and levelled', amount: 3, recipe: listRecipe(1, 1, 'R'.repeat(90)) }),
  ]);
  const row = rowsOf(result)[0];
  assert.ok(t.utf8Length(row[5]) <= LIMIT.food);
  assert.ok(t.utf8Length(row[6]) <= LIMIT.amount);
  assert.ok(t.utf8Length(row[7]) <= LIMIT.info);
  const many = [];
  for (let i = 0; i < 150; i++) many.push(entry('\u00e9pinard ' + i + ' '.repeat(3) + 'x'.repeat(30), { foodId: 300 + i, recipe: listRecipe(1, 1, 'Soupe \u00e0 l\u2019oignon') }));
  for (const chunk of t.packRecords(built(many).records)) assert.ok(t.utf8Length(chunk.data) <= t.LIMIT.data);
});

test('queued checks apply to entries in order', () => {
  const entries = s.parseEntries([{ results: [entry('a', { id: 1 }), entry('b', { id: 2 }), entry('c', { id: 3 })] }]);
  s.applyQueue(entries, [{ ids: [1, 2], checked: true, at: NOW }, { ids: [2], checked: false, at: NOW + 1 }, { ids: [], checked: true }]);
  assert.deepEqual(entries.map((e) => [e.checked, e.completed]), [[true, NOW], [false, 0], [false, 0]]);
  assert.deepEqual(s.cleanQueue([null, { ids: 'x' }, { ids: [4, '5', 0], checked: 1 }]), [{ ids: [4, 5], checked: false, at: 0 }]);
});

test('the phone\u2019s copy and preferences survive storage, or are dropped', () => {
  const copy = s.makeCopy(NOW, s.parseEntries([{ results: [entry('a')] }]), [], [], [], 4);
  assert.deepEqual(s.cleanCopy(JSON.parse(JSON.stringify(copy))), copy);
  assert.equal(s.cleanCopy({ ...copy, v: 0 }), null);
  assert.equal(s.cleanCopy(null), null);
  assert.deepEqual(s.cleanPrefs({ store: '3', filter: -1 }), { store: 3, filter: -1 });
  assert.deepEqual(s.cleanPrefs({ store: -2, filter: -5 }), { store: 0, filter: 0 });
});

test('copy changes mirror what Tandoor was asked to do', () => {
  const recipe = listRecipe(5, 1, 'Chili');
  const entries = s.parseEntries([{ results: [
    entry('a', { id: 1, foodId: 1, recipe }), entry('b', { id: 2, foodId: 2 }), entry('a', { id: 3, foodId: 1 }),
  ] }]);
  s.setDelay(entries, [2], NOW);
  s.setCategory(entries, 1, { id: 9, name: 'Spices' });
  s.setLists(entries, [1, 2], [4]);
  assert.deepEqual(entries.map((e) => [e.delay, e.food.category && e.food.category.id, e.lists]), [[0, 9, [4]], [NOW, null, [4]], [0, 9, []]]);
  assert.deepEqual(s.withoutEntries(entries, [1, 2]).map((e) => e.id), [3]);
  assert.deepEqual(s.withoutRecipe(entries, 5).map((e) => e.id), [2, 3]);
});

test('stores keep their aisle order, and preferences fall back to Tandoor\u2019s defaults', () => {
  const stores = s.parseStores({ results: [{ id: 1, name: 'Lidl', category_to_supermarket: [
    { id: 3, category: category(5, 'Pantry'), order: 2 }, { id: 1, category: category(1, 'Produce'), order: 0 }, { id: 2, category: category(3, 'Dairy'), order: 1 },
  ] }, { id: 0, name: 'broken' }] });
  assert.deepEqual(stores, [{ id: 1, name: 'Lidl', categories: [1, 3, 5] }]);
  assert.equal(s.parseDelay([{ default_delay: 2.5 }]), 2.5);
  assert.equal(s.parseDelay([{ default_delay: 0 }]), s.DEFAULT_DELAY);
  assert.equal(s.parseDelay(null), s.DEFAULT_DELAY);
  assert.equal(s.delayUntil(NOW, 4), '2026-12-03T16:00:00.000Z');
});
