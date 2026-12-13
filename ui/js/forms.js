// Generic settings forms: controls are built from the engine's parameter descriptions (op "schema"),
// so new parameters in the model show up without UI code.

import { h } from './dom.js';
import { t, paramLabel, enumLabel } from './i18n.js';
import { hasFilePicker, pickFolder, pickFile } from './winchrome.js';

const schemaCache = new Map();  // pattern → Promise<{key: spec}>

export function schemaFor(conn, pattern) {
  if (!schemaCache.has(pattern)) {
    schemaCache.set(pattern, conn.request('schema', { paths: [pattern] }).then((r) => (r.ok ? r.params || {} : {})));
  }
  return schemaCache.get(pattern);
}

export function clearSchemaCache() { schemaCache.clear(); }

// Special values ("0 = off") share a few labels; they are translated as ui.special.<slug>.
function specialLabel(label) {
  const key = 'ui.special.' + String(label).toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '');
  const v = t(key);
  return v === key.split('.').pop().replace(/_/g, ' ') ? label : v;
}

function unitText(spec) { return spec.unit ? h('span', { class: 'sb-unit' }, spec.unit) : null; }

// A path with a Browse button (only inside the SoundBar window, where Windows can show its folder dialog).
function pathControl(scope, store, key, label) {
  const el = h('input', { type: 'text', class: 'sb-in', 'aria-label': label, autocomplete: 'off', spellcheck: 'false' });
  el.addEventListener('change', () => store.set(key, el.value));
  scope.add(store.watch(key, (v) => { if (document.activeElement !== el) el.value = v ?? ''; }));
  const browse = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    const path = await (/\.(file|sofa)$/.test(key) ? pickFile() : pickFolder());
    if (path) store.set(key, path);
  } }, t('ui.action.browse'));
  const reset = h('button', { type: 'button', class: 'sb-btn', title: t('ui.action.reset'), 'aria-label': t('ui.action.reset'), onclick: () => store.set(key, '') }, '↺');
  return h('span', { class: 'sb-pathwrap' }, el, browse, reset);
}

// One control for one parameter, bound to the store both ways.
export function paramControl(scope, store, key, spec, { label = paramLabel(key) } = {}) {
  let el;
  const type = spec.type;
  if (type === 'bool') {
    el = h('input', { type: 'checkbox', class: 'sb-switch', role: 'switch', 'aria-label': label });
    el.addEventListener('change', () => store.set(key, el.checked));
    scope.add(store.watch(key, (v) => { el.checked = !!v; }));
    return el;
  }
  if (type === 'enum') {
    el = h('select', { class: 'sb-sel', 'aria-label': label }, (spec.values || []).map((v) => h('option', { value: v }, enumLabel(key, v))));
    el.addEventListener('change', () => store.set(key, el.value));
    scope.add(store.watch(key, (v) => { el.value = String(v); }));
    return el;
  }
  if (type === 'int' || type === 'float') {
    const min = spec.hard_min ?? spec.min;
    const max = spec.hard_max ?? spec.max;
    const special = spec.special || [];
    const listId = spec.presets || spec.allowed ? 'dl-' + key.replace(/[^a-z0-9]/gi, '_') : null;
    el = h('input', { type: 'number', class: 'sb-in sb-mono', 'aria-label': label, step: spec.step || 'any',
      min: special.length ? undefined : min, max: special.length ? undefined : max, list: listId });
    el.addEventListener('change', () => {
      if (el.value === '') return;
      const v = Number(el.value);
      store.set(key, type === 'int' ? Math.round(v) : v);
    });
    scope.add(store.watch(key, (v) => { if (document.activeElement !== el) el.value = v ?? ''; }));
    const parts = [el, unitText(spec)];
    if (listId) parts.push(h('datalist', { id: listId }, (spec.presets || spec.allowed).map((v) => h('option', { value: v }))));
    if (special.length) parts.push(h('span', { class: 'sb-hint' }, special.map((s) => `${s.value} = ${specialLabel(s.label)}`).join(' · ')));
    return h('span', { class: 'sb-numwrap' }, parts);
  }
  if (type === 'color') {
    el = h('input', { type: 'color', class: 'sb-color', 'aria-label': label });
    el.addEventListener('change', () => store.set(key, el.value));
    scope.add(store.watch(key, (v) => { el.value = v || '#000000'; }));
    return el;
  }
  const secret = /password|secret|token/.test(key);
  if (type === 'path' && hasFilePicker()) return pathControl(scope, store, key, label);
  el = h('input', { type: secret ? 'password' : 'text', class: 'sb-in', 'aria-label': label, autocomplete: secret ? 'new-password' : 'off', spellcheck: 'false' });
  el.addEventListener('change', () => store.set(key, el.value));
  scope.add(store.watch(key, (v) => { if (document.activeElement !== el) el.value = v ?? ''; }));
  return el;
}

function settingRow(label, control, hint, key) {
  return h('div', { class: 'sb-set-row', 'data-setting': key },
    h('div', null, h('div', { class: 'sb-set-label' }, label), hint ? h('div', { class: 'sb-hint' }, hint) : null),
    h('div', { class: 'sb-set-ctl' }, control));
}

// Rows for every parameter matching the patterns (flat parameters; arrays are skipped unless `arrays`).
export function paramRows(scope, ctx, patterns, { exclude = [], arrays = false, hints = {}, enumValues = {} } = {}) {
  const box = h('div', { class: 'sb-param-rows', 'aria-busy': 'true' });
  Promise.all(patterns.map((p) => schemaFor(ctx.conn, p))).then(async (schemas) => {
    await ctx.store.load(patterns);
    if (!box.isConnected) return;
    const rows = [];
    for (const [i, schema] of schemas.entries()) {
      const explicitIndices = (patterns[i].match(/\[\d+\]/g) || []).length;
      for (const [key, spec] of Object.entries(schema)) {
        if (!arrays && (key.match(/\[\d+\]/g) || []).length > explicitIndices) continue;
        if (exclude.some((e) => key === e || key.startsWith(e + '.') || key.startsWith(e + '['))) continue;
        const values = enumValues[key];
        const control = paramControl(scope, ctx.store, key, values ? { ...spec, values } : spec);
        rows.push(settingRow(paramLabel(key), control, hints[key] || null, key));
      }
    }
    box.replaceChildren(...rows);
    box.removeAttribute('aria-busy');
  });
  return box;
}

// Table for an array group, e.g. "vban.in[*]": one row per index, one column per field.
export function paramTable(scope, ctx, pattern, { rowLabel = (i) => String(i + 1), fields = null, includeRow = () => true } = {}) {
  const box = h('div', { class: 'sb-table-wrap sb-scroll', 'aria-busy': 'true' });
  const base = pattern.replace(/\[\*\]$/, '');
  schemaFor(ctx.conn, pattern).then(async (schema) => {
    await ctx.store.load([pattern]);
    const byIndex = new Map();
    const cols = [];
    for (const [key, spec] of Object.entries(schema)) {
      const m = key.slice(base.length).match(/^\[(\d+)\]\.(.+)$/);
      if (!m) continue;
      const [, i, field] = m;
      if (fields && !fields.includes(field)) continue;
      if (!cols.includes(field)) cols.push(field);
      if (!byIndex.has(Number(i))) byIndex.set(Number(i), new Map());
      byIndex.get(Number(i)).set(field, [key, spec]);
    }
    const unitOf = (c) => byIndex.values().next().value?.get(c)?.[1]?.unit;
    const head = h('tr', null, h('th', { scope: 'col' }, '#'),
      cols.map((c) => h('th', { scope: 'col' }, paramLabel(`${base}[0].${c}`), unitOf(c) ? h('span', { class: 'sb-unit' }, ` (${unitOf(c)})`) : null)));
    const body = [...byIndex.keys()].filter(includeRow).sort((a, b) => a - b).map((i) => h('tr', null,
      h('th', { scope: 'row' }, rowLabel(i)),
      cols.map((c) => {
        const cell = byIndex.get(i).get(c);
        return h('td', { 'data-setting': cell?.[0] }, cell ? paramControl(scope, ctx.store, cell[0], cell[1], { label: `${paramLabel(cell[0])} ${rowLabel(i)}` }) : null);
      })));
    box.replaceChildren(h('table', { class: 'sb-table' }, h('thead', null, head), h('tbody', null, body)));
    box.removeAttribute('aria-busy');
  });
  return box;
}

// A row of toggles for a per-strip or per-bus bool array, e.g. "recorder.arm[*]".
export function boolChips(scope, store, pattern, count, name, visible = () => true) {
  const base = pattern.replace(/\[\*\]$/, '');
  return h('div', { class: 'sb-chips', role: 'group', 'aria-label': paramLabel(base + '[0]') },
    Array.from({ length: count }, (_, i) => i).filter(visible).map((i) => {
      const key = `${base}[${i}]`;
      const b = h('button', { type: 'button', class: 'sb-chip', 'aria-pressed': 'false' }, name(i));
      b.addEventListener('click', () => store.set(key, b.getAttribute('aria-pressed') !== 'true'));
      scope.add(store.watch(key, (v) => b.setAttribute('aria-pressed', v ? 'true' : 'false')));
      return b;
    }));
}

export { settingRow };
