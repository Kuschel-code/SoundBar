// Equalizer page: the curve of the 6-band EQ of any input or bus. Drag a point to change frequency and gain,
// turn the mouse wheel on it for the Q; the table below has the exact values.

import { h, Scope } from './dom.js';
import { t, enumLabel, paramLabel } from './i18n.js';
import { layoutInfo, stripName, busName } from './console.js';
import { hasApp } from './features.js';
import { totalResponseDb, freqToX, xToFreq, gainToY, yToGain, EQ_TYPES } from './eqmath.js';

const W = 760, H = 300, RANGE = 18, CELLS = 6;
const DEF = {
  type: ['lshelf', 'peak', 'peak', 'peak', 'peak', 'hshelf'], freq: [80, 250, 800, 2500, 6000, 12000], q: [1, 1.41, 1.41, 1.41, 1.41, 1],
};
const COLORS = ['#7FA7E8', '#5CC0B8', '#8FD16B', '#E0B050', '#E5865B', '#E27A9C'];

export function renderEq(scope, ctx) {
  const { store } = ctx;
  const { strips, buses } = layoutInfo(store, ctx.counts);
  const targets = [
    ...strips.map((s) => ({ prefix: `strip[${s.index}].`, label: stripName(store, s) })),
    ...buses.map((b) => ({ prefix: `bus[${b.index}].`, label: busName(store, b) })),
  ];
  let current = 0;
  try { const saved = Number(sessionStorage.getItem('sb-eq-target')); if (saved >= 0 && saved < targets.length) current = saved; } catch { /* storage unavailable */ }
  let selected = 1;
  const abMemory = new Map();  // target prefix → { active: 'a'|'b', a: {key: value}, b: {key: value} }
  const base = () => targets[current].prefix;
  const cellKey = (c, field) => `${base()}eq.ch[0].cell[${c}].${field}`;
  const cell = (c) => ({
    on: store.get(cellKey(c, 'on'), true) !== false,
    type: store.get(cellKey(c, 'type'), DEF.type[c]),
    freq: Number(store.get(cellKey(c, 'freq'), DEF.freq[c])),
    gain: Number(store.get(cellKey(c, 'gain'), 0)),
    q: Number(store.get(cellKey(c, 'q'), DEF.q[c])),
    slope: store.get(cellKey(c, 'slope'), '12'),
  });

  const svg = h('svg', { viewBox: `0 0 ${W} ${H}`, class: 'sb-eq-graph', role: 'img', 'aria-label': t('ui.nav.eq') });
  const table = h('div', { class: 'sb-eq-table' });
  const power = h('input', { type: 'checkbox', 'aria-label': paramLabel('strip[0].eq.on') });
  const select = h('select', { class: 'sb-sel', 'aria-label': t('ui.nav.eq') }, targets.map((x, i) => h('option', { value: String(i) }, x.label)));
  select.value = String(current);

  const gridLines = () => {
    const out = [];
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const x = freqToX(f, W);
      out.push(h('line', { x1: x, y1: 0, x2: x, y2: H, class: 'sb-eq-grid' }),
        h('text', { x: x + 3, y: H - 4, class: 'sb-eq-label' }, f >= 1000 ? `${f / 1000}k` : String(f)));
    }
    for (const g of [-12, -6, 0, 6, 12]) {
      const y = gainToY(g, H, RANGE);
      out.push(h('line', { x1: 0, y1: y, x2: W, y2: y, class: g === 0 ? 'sb-eq-zero' : 'sb-eq-grid' }),
        h('text', { x: 4, y: y - 3, class: 'sb-eq-label' }, `${g > 0 ? '+' : ''}${g}`));
    }
    return out;
  };

  const draw = () => {
    const cells = Array.from({ length: CELLS }, (_, c) => cell(c));
    const pts = [];
    for (let i = 0; i <= 200; i++) {
      const x = (i / 200) * W;
      const f = xToFreq(x, W);
      pts.push(`${x.toFixed(1)},${gainToY(totalResponseDb(cells, f), H, RANGE).toFixed(1)}`);
    }
    const on = store.get(`${base()}eq.on`, false) === true;
    svg.replaceChildren(
      ...gridLines(),
      h('polyline', { points: pts.join(' '), class: 'sb-eq-curve' + (on ? '' : ' off'), fill: 'none' }),
      ...cells.map((c, i) => h('circle', {
        cx: freqToX(c.freq, W), cy: gainToY(c.gain, H, RANGE), r: i === selected ? 9 : 7, fill: COLORS[i], class: 'sb-eq-point' + (c.on ? '' : ' off') + (i === selected ? ' sel' : ''),
        'data-cell': String(i), tabindex: 0, role: 'slider', 'aria-label': `${t('ui.console.eq')} ${i + 1}`,
        'aria-valuetext': `${Math.round(c.freq)} Hz, ${c.gain.toFixed(1)} dB`,
      })));
    power.checked = on;
  };

  const drawTable = () => {
    table.replaceChildren(...Array.from({ length: CELLS }, (_, c) => {
      const num = (field, min, max, step) => {
        const el = h('input', { type: 'number', class: 'sb-in sb-mono', min, max, step, 'aria-label': `${t('ui.console.eq')} ${c + 1} ${field}` });
        el.value = String(Number(cell(c)[field].toFixed ? cell(c)[field].toFixed(field === 'freq' ? 0 : field === 'q' ? 2 : 1) : cell(c)[field]));
        el.addEventListener('change', () => { if (el.value !== '') store.set(cellKey(c, field), field === 'freq' ? Math.round(Number(el.value)) : Number(el.value)); });
        return el;
      };
      const type = h('select', { class: 'sb-sel', 'aria-label': `${t('ui.console.eq')} ${c + 1}` }, EQ_TYPES.map((v) => h('option', { value: v }, enumLabel(cellKey(c, 'type'), v))));
      type.value = cell(c).type;
      type.addEventListener('change', () => store.set(cellKey(c, 'type'), type.value));
      const on = h('input', { type: 'checkbox', 'aria-label': `${t('ui.console.eq')} ${c + 1}` });
      on.checked = cell(c).on;
      on.addEventListener('change', () => store.set(cellKey(c, 'on'), on.checked));
      return h('div', { class: 'sb-eq-col' + (c === selected ? ' sel' : ''), style: { '--c': COLORS[c] }, onclick: () => { selected = c; draw(); drawTable(); } },
        h('div', { class: 'sb-eq-colhead' }, h('i'), String(c + 1), on), type, num('freq', 10, 24000, 1), num('gain', -36, 18, 0.1), num('q', 0.1, 100, 0.01));
    }));
  };

  // Dragging the points (pointer events: mouse, touch and pen)
  let drag = null;
  let queued = false;
  svg.addEventListener('pointerdown', (e) => {
    const p = e.target.closest('.sb-eq-point');
    if (!p) return;
    selected = Number(p.dataset.cell);
    drag = selected;
    svg.setPointerCapture(e.pointerId);
    draw();
    drawTable();
  });
  svg.addEventListener('pointermove', (e) => {
    if (drag === null) return;
    const r = svg.getBoundingClientRect();
    const f = xToFreq(((e.clientX - r.left) / r.width) * W, W);
    const g = yToGain(((e.clientY - r.top) / r.height) * H, H, RANGE);
    store.set(cellKey(drag, 'freq'), Math.round(f));
    if (cell(drag).type !== 'lp' && cell(drag).type !== 'hp') store.set(cellKey(drag, 'gain'), Math.round(g * 10) / 10);
    if (!queued) { queued = true; requestAnimationFrame(() => { queued = false; draw(); }); }
  });
  const stop = () => { if (drag !== null) { drag = null; drawTable(); } };
  svg.addEventListener('pointerup', stop);
  svg.addEventListener('pointercancel', stop);
  svg.addEventListener('wheel', (e) => {
    e.preventDefault();
    const q = Math.max(0.1, Math.min(100, cell(selected).q * Math.exp(-e.deltaY / 400)));
    store.set(cellKey(selected, 'q'), Math.round(q * 100) / 100);
  }, { passive: false });
  svg.addEventListener('dblclick', (e) => {
    const p = e.target.closest('.sb-eq-point');
    if (p) store.set(cellKey(Number(p.dataset.cell), 'on'), !cell(Number(p.dataset.cell)).on);
  });
  svg.addEventListener('keydown', (e) => {
    const p = e.target.closest('.sb-eq-point');
    if (!p) return;
    const c = Number(p.dataset.cell);
    const step = e.shiftKey ? 3 : 0.5;
    if (e.key === 'ArrowUp') store.set(cellKey(c, 'gain'), Math.min(18, cell(c).gain + step));
    else if (e.key === 'ArrowDown') store.set(cellKey(c, 'gain'), Math.max(-36, cell(c).gain - step));
    else if (e.key === 'ArrowRight') store.set(cellKey(c, 'freq'), Math.min(24000, Math.round(cell(c).freq * 1.06)));
    else if (e.key === 'ArrowLeft') store.set(cellKey(c, 'freq'), Math.max(10, Math.round(cell(c).freq / 1.06)));
    else return;
    e.preventDefault();
  });

  // A/B Compare app: two memories of the cells; switching saves the current values and loads the other ones.
  const ab = h('div', { class: 'sb-chips', role: 'group', 'aria-label': paramLabel('strip[0].eq.ab') });
  const abKeys = () => Array.from({ length: CELLS }, (_, c) => ['on', 'type', 'freq', 'gain', 'q'].map((f) => cellKey(c, f))).flat();
  const drawAb = () => {
    const m = abMemory.get(base()) || { active: 'a' };
    ab.replaceChildren(...['a', 'b'].map((slot) => h('button', { type: 'button', class: 'sb-chip', 'aria-pressed': String(m.active === slot), onclick: () => {
      const mem = abMemory.get(base()) || { active: 'a', a: null, b: null };
      if (mem.active === slot) return;
      mem[mem.active] = Object.fromEntries(abKeys().map((k) => [k, store.get(k)]));
      mem.active = slot;
      if (mem[slot]) for (const [k, v] of Object.entries(mem[slot])) { if (v !== undefined) store.set(k, v); }
      abMemory.set(base(), mem);
      drawAb();
    } }, slot.toUpperCase())));
  };
  power.addEventListener('change', () => store.set(`${base()}eq.on`, power.checked));
  let tabScope = new Scope();
  scope.add(() => tabScope.dispose());
  const watch = () => {
    tabScope.dispose();
    tabScope = new Scope();
    let queuedTable = false;
    tabScope.add(store.watchAll((v, key) => {
      if (!key.startsWith(base()) || !key.includes('eq')) return;
      draw();
      if (drag === null && !queuedTable) { queuedTable = true; setTimeout(() => { queuedTable = false; if (drag === null && !document.activeElement?.closest?.('.sb-eq-table')) drawTable(); }, 120); }
    }));
  };
  const load = async () => {
    await store.load([`${base()}eq`, `${base()}eq.ch[0].cell[*]`]);
    draw();
    drawTable();
    watch();
    drawAb();
  };
  select.addEventListener('change', () => {
    current = Number(select.value);
    try { sessionStorage.setItem('sb-eq-target', String(current)); } catch { /* storage unavailable */ }
    load();
  });
  load();
  return h('div', { class: 'sb-eqpage sb-scroll' },
    h('div', { class: 'sb-eq-top' }, select, h('label', { class: 'sb-eq-power' }, power, t('ui.state.on')), hasApp(ctx, 'sb.ab-compare') ? ab : null),
    h('div', { class: 'sb-eq-wrap' }, svg),
    table);
}
