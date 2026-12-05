// UI logic tests: node --test ui/tests/*.test.mjs   (Node ≥ 20, no dependencies)
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

import { pluralCategory, format } from '../js/i18n.js';
import { dbToPos, posToDb, fmtDb } from '../js/controls.js';

test('plural rules match the C++ families', () => {
  const cases = [
    ['east_slavic', 1, 'one'], ['east_slavic', 2, 'few'], ['east_slavic', 5, 'many'], ['east_slavic', 11, 'many'], ['east_slavic', 21, 'one'], ['east_slavic', 112, 'many'],
    ['polish', 1, 'one'], ['polish', 22, 'few'], ['polish', 12, 'many'], ['polish', 21, 'many'],
    ['arabic', 0, 'zero'], ['arabic', 2, 'two'], ['arabic', 3, 'few'], ['arabic', 11, 'many'], ['arabic', 100, 'other'], ['arabic', 103, 'few'],
    ['zero_one', 0, 'one'], ['zero_one', 2, 'other'], ['one', 0, 'other'], ['filipino', 4, 'other'], ['filipino', 10, 'one'], ['other', 1, 'other'],
  ];
  for (const [family, n, want] of cases) assert.equal(pluralCategory(family, n), want, `${family} ${n}`);
});

test('placeholders', () => {
  assert.equal(format('{n} apps for “{profile}”', { n: 3, profile: 'Studio' }), '3 apps for “Studio”');
  assert.equal(format('{missing} stays', {}), '{missing} stays');
});

test('fader travel: −60 … −20 dB lower half, 0 dB at about 81 %', () => {
  assert.equal(dbToPos(-60), 0);
  assert.equal(dbToPos(-20), 0.5);
  assert.equal(dbToPos(12), 1);
  assert.ok(Math.abs(dbToPos(0) - 0.8125) < 1e-9);
  for (const db of [-55, -20, -6, 0, 6.5, 12]) assert.ok(Math.abs(posToDb(dbToPos(db)) - db) < 1e-9);
  assert.equal(fmtDb(-6), '−6.0');
  assert.equal(fmtDb(-200), '−∞');
});

test('every ui.* key the interface uses exists in the English catalog', () => {
  const en = JSON.parse(readFileSync(new URL('../../i18n/en.json', import.meta.url))).strings;
  const used = new Set();
  for (const f of ['app.js', 'apps.js', 'console.js', 'controls.js', 'settings.js']) {
    const src = readFileSync(new URL('../js/' + f, import.meta.url), 'utf8');
    for (const m of src.matchAll(/\bt[p]?\('(ui(?:\.[a-z0-9_]+){2,})'/g)) used.add(m[1]);
    for (const m of src.matchAll(/'ui\.nav\.' \+/g)) for (const p of ['console', 'apps', 'settings']) used.add('ui.nav.' + p);
  }
  const missing = [...used].filter((k) => !(k in en));
  assert.deepEqual(missing, []);
  assert.ok(used.size > 30);
});

test('store: global watchers see real changes only', async () => {
  const { ParamStore } = await import('../js/store.js');
  const conn = { onEvent() {}, request: async (op, a) => (op === 'set' ? { ok: true, path: a.path, value: a.value } : { ok: true }) };
  const store = new ParamStore(conn);
  const seen = [];
  store.watchAll((v, k) => seen.push(`${k}=${v}`));
  store.apply('strip[0].gain', 0);          // first load
  store.apply('strip[0].gain', 0);          // repeated value
  await store.set('strip[0].gain', -6);     // optimistic + confirmed reply
  store.apply('strip[0].mute', true);       // first load of another key
  store.apply('strip[0].mute', false);      // event from another client
  assert.deepEqual(seen, ['strip[0].gain=-6', 'strip[0].mute=false']);
});
