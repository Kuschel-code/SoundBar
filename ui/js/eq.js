// Equalizer page: the 6-band EQ of any input or bus. A large curve with a handle per band (drag = frequency and gain,
// wheel = Q), a band strip below, and big sliders for the selected band.

import { h, Scope } from './dom.js';
import { t, enumLabel, paramLabel } from './i18n.js';
import { layoutInfo, stripName, busName } from './console.js';
import { totalResponseDb, freqToX, xToFreq, gainToY, yToGain, EQ_TYPES } from './eqmath.js';
import { hasApp } from './features.js';

const W = 1000, H = 400, RANGE = 18, CELLS = 6;
const DEF = { type: ['lshelf', 'peak', 'peak', 'peak', 'peak', 'hshelf'], freq: [80, 250, 800, 2500, 6000, 12000], q: [1, 1.41, 1.41, 1.41, 1.41, 1] };
const COLORS = ['#7FA7E8', '#5CC0B8', '#8FD16B', '#E0B050', '#E5865B', '#E27A9C'];
const SHORT = { peak: 'PK', lshelf: 'LS', hshelf: 'HS', lp: 'LP', hp: 'HP', notch: 'NO', bp: 'BP' };
const NS = 'http://www.w3.org/2000/svg';
const svgEl = (tag, attrs = {}, ...kids) => {
  const e = document.createElementNS(NS, tag);
  for (const [k, v] of Object.entries(attrs)) if (v !== null && v !== undefined) e.setAttribute(k, String(v));
  for (const c of kids.flat()) if (c !== null && c !== undefined) e.append(c.nodeType ? c : document.createTextNode(String(c)));
  return e;
};
const fmtFreq = (f) => (f >= 1000 ? `${(f / 1000).toFixed(f >= 10000 ? 1 : 2).replace(/\.?0+$/, '')} kHz` : `${Math.round(f)} Hz`);
const logSlider = (v, lo, hi) => Math.round((Math.log(v / lo) / Math.log(hi / lo)) * 1000);
const fromLogSlider = (p, lo, hi) => lo * (hi / lo) ** (p / 1000);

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
  const abMemory = new Map();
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

  // ── header ──
  const select = h('select', { class: 'sb-sel sb-eq2-target', 'aria-label': t('ui.nav.eq') }, targets.map((x, i) => h('option', { value: String(i) }, x.label)));
  select.value = String(current);
  const power = h('input', { type: 'checkbox', 'aria-label': paramLabel('strip[0].eq.on') });
  const ab = h('div', { class: 'sb-chips', role: 'group', 'aria-label': paramLabel('strip[0].eq.ab') });

  // ── graph ──
  const svg = svgEl('svg', { viewBox: `0 0 ${W} ${H}`, class: 'sb-eq2-svg', role: 'img', 'aria-label': t('ui.nav.eq') });
  const draw = () => {
    const cells = Array.from({ length: CELLS }, (_, c) => cell(c));
    const on = store.get(`${base()}eq.on`, false) === true;
    const kids = [
      svgEl('defs', {}, svgEl('linearGradient', { id: 'sbEqFill', x1: 0, y1: 0, x2: 0, y2: 1 },
        svgEl('stop', { offset: '0%', 'stop-color': 'var(--accent)', 'stop-opacity': on ? 0.5 : 0.18 }),
        svgEl('stop', { offset: '100%', 'stop-color': 'var(--accent)', 'stop-opacity': 0.02 }))),
    ];
    for (const f of [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]) {
      const x = freqToX(f, W);
      kids.push(svgEl('line', { x1: x, y1: 0, x2: x, y2: H, class: 'sb-eq2-grid' }), svgEl('text', { x: x + 4, y: H - 6, class: 'sb-eq2-label' }, f >= 1000 ? `${f / 1000}k` : String(f)));
    }
    for (const g of [-18, -12, -6, 0, 6, 12, 18]) {
      const y = gainToY(g, H, RANGE);
      kids.push(svgEl('line', { x1: 0, y1: y, x2: W, y2: y, class: g === 0 ? 'sb-eq2-zero' : 'sb-eq2-grid' }), svgEl('text', { x: 6, y: y - 4, class: 'sb-eq2-label' }, `${g > 0 ? '+' : ''}${g}`));
    }
    const pts = [];
    for (let i = 0; i <= 240; i++) {
      const x = (i / 240) * W;
      pts.push([x, gainToY(totalResponseDb(cells, xToFreq(x, W)), H, RANGE)]);
    }
    const zero = gainToY(0, H, RANGE);
    kids.push(svgEl('path', { d: `M0 ${zero} ` + pts.map(([x, y]) => `L${x.toFixed(1)} ${y.toFixed(1)}`).join(' ') + ` L${W} ${zero} Z`, fill: 'url(#sbEqFill)' }),
      svgEl('path', { d: 'M' + pts.map(([x, y]) => `${x.toFixed(1)} ${y.toFixed(1)}`).join(' L'), class: 'sb-eq2-curve' + (on ? '' : ' off'), fill: 'none' }));
    cells.forEach((c, i) => {
      const x = freqToX(c.freq, W), y = gainToY(c.type === 'lp' || c.type === 'hp' ? 0 : c.gain, H, RANGE);
      const isSel = i === selected;
      if (isSel) kids.push(svgEl('line', { x1: x, y1: 0, x2: x, y2: H, class: 'sb-eq2-guide', stroke: COLORS[i] }));
      kids.push(svgEl('g', { class: 'sb-eq2-point' + (c.on ? '' : ' off') + (isSel ? ' sel' : ''), 'data-cell': i, tabindex: 0, role: 'slider',
        'aria-label': `${t('ui.console.eq')} ${i + 1}`, 'aria-valuetext': `${fmtFreq(c.freq)}, ${c.gain.toFixed(1)} dB` },
      svgEl('circle', { cx: x, cy: y, r: isSel ? 15 : 12, fill: COLORS[i] }), svgEl('text', { x, y: y + 4.5, class: 'sb-eq2-num' }, String(i + 1))));
      if (isSel) {
        const label = `${fmtFreq(c.freq)} · ${c.gain >= 0 ? '+' : ''}${c.gain.toFixed(1)} dB · Q ${c.q.toFixed(2)}`;
        const bx = Math.max(8, Math.min(W - 232, x - 112)), by = y < 60 ? y + 26 : y - 50;
        kids.push(svgEl('rect', { x: bx, y: by, width: 224, height: 26, rx: 7, class: 'sb-eq2-tip' }), svgEl('text', { x: bx + 112, y: by + 17.5, class: 'sb-eq2-tiptext' }, label));
      }
    });
    svg.replaceChildren(...kids);
    power.checked = on;
  };

  // ── band strip and detail ──
  const bandStrip = h('div', { class: 'sb-eq2-bands', role: 'tablist' });
  const detail = h('div', { class: 'sb-eq2-detail' });
  const drawBands = () => {
    bandStrip.replaceChildren(...Array.from({ length: CELLS }, (_, c) => {
      const v = cell(c);
      return h('button', { type: 'button', role: 'tab', class: 'sb-eq2-band' + (c === selected ? ' sel' : '') + (v.on ? '' : ' off'), style: { '--c': COLORS[c] }, 'aria-selected': String(c === selected),
        onclick: () => { selected = c; draw(); drawBands(); drawDetail(); } },
      h('span', { class: 'sb-eq2-dot' }, String(c + 1)), h('span', { class: 'sb-eq2-bt' }, `${SHORT[v.type] || ''} · ${fmtFreq(v.freq)}`),
      h('span', { class: 'sb-eq2-bg sb-mono' }, v.type === 'lp' || v.type === 'hp' ? '' : `${v.gain >= 0 ? '+' : ''}${v.gain.toFixed(1)} dB`));
    }));
  };
  const sliderRow = (label, unit, min, max, step, value, toSlider, fromSlider, commit, disabled = false) => {
    const input = h('input', { type: 'range', class: 'sb-eq2-slider', min, max, step, 'aria-label': label });
    input.value = String(toSlider(value));
    input.disabled = disabled;
    const num = h('input', { type: 'number', class: 'sb-in sb-mono sb-eq2-num-in', step: 'any', 'aria-label': label });
    num.value = String(Number(value.toFixed(unit === 'Hz' ? 0 : 2)));
    num.disabled = disabled;
    input.addEventListener('input', () => { const v = fromSlider(Number(input.value)); num.value = String(Number(v.toFixed(unit === 'Hz' ? 0 : 2))); commit(v); });
    num.addEventListener('change', () => { if (num.value !== '') { commit(Number(num.value)); input.value = String(toSlider(Number(num.value))); } });
    return h('div', { class: 'sb-eq2-row' }, h('span', { class: 'sb-eq2-lab' }, label), input, h('span', { class: 'sb-eq2-val' }, num, h('span', { class: 'sb-unit' }, unit)));
  };
  const drawDetail = () => {
    const c = cell(selected);
    const typeChips = h('div', { class: 'sb-chips', role: 'radiogroup', 'aria-label': paramLabel('strip[0].eq.ch[0].cell[0].type') },
      EQ_TYPES.map((v) => h('button', { type: 'button', class: 'sb-chip', role: 'radio', 'aria-checked': String(c.type === v), onclick: () => store.set(cellKey(selected, 'type'), v) }, enumLabel(cellKey(selected, 'type'), v))));
    const flat = c.type === 'lp' || c.type === 'hp';
    const on = h('input', { type: 'checkbox', 'aria-label': t('ui.state.on') });
    on.checked = c.on;
    on.addEventListener('change', () => store.set(cellKey(selected, 'on'), on.checked));
    detail.style.setProperty('--c', COLORS[selected]);
    detail.replaceChildren(
      h('div', { class: 'sb-eq2-dhead' }, h('span', { class: 'sb-eq2-dot big' }, String(selected + 1)), typeChips,
        h('label', { class: 'sb-eq2-on' }, on, t('ui.state.on')),
        h('button', { type: 'button', class: 'sb-btn', onclick: () => {
          store.set(cellKey(selected, 'type'), DEF.type[selected]); store.set(cellKey(selected, 'freq'), DEF.freq[selected]);
          store.set(cellKey(selected, 'gain'), 0); store.set(cellKey(selected, 'q'), DEF.q[selected]); store.set(cellKey(selected, 'on'), true);
        } }, t('ui.action.reset'))),
      sliderRow(paramLabel('strip[0].eq.ch[0].cell[0].freq'), 'Hz', 0, 1000, 1, c.freq, (v) => logSlider(v, 20, 20000), (p) => fromLogSlider(p, 20, 20000), (v) => store.set(cellKey(selected, 'freq'), Math.round(Math.max(10, Math.min(24000, v))))),
      sliderRow(paramLabel('strip[0].eq.ch[0].cell[0].gain'), 'dB', -18, 18, 0.1, c.gain, (v) => Math.max(-18, Math.min(18, v)), (p) => Math.round(p * 10) / 10, (v) => store.set(cellKey(selected, 'gain'), Math.max(-36, Math.min(18, v))), flat),
      sliderRow(paramLabel('strip[0].eq.ch[0].cell[0].q'), '', 0, 1000, 1, c.q, (v) => logSlider(Math.max(0.1, v), 0.1, 20), (p) => Math.round(fromLogSlider(p, 0.1, 20) * 100) / 100, (v) => store.set(cellKey(selected, 'q'), Math.max(0.1, Math.min(100, v)))));
  };

  // ── dragging ──
  let drag = null;
  let queued = false;
  svg.addEventListener('pointerdown', (e) => {
    const p = e.target.closest('.sb-eq2-point');
    if (!p) return;
    selected = Number(p.dataset.cell);
    drag = selected;
    svg.setPointerCapture(e.pointerId);
    draw(); drawBands(); drawDetail();
  });
  svg.addEventListener('pointermove', (e) => {
    if (drag === null) return;
    const r = svg.getBoundingClientRect();
    store.set(cellKey(drag, 'freq'), Math.round(xToFreq(((e.clientX - r.left) / r.width) * W, W)));
    const type = cell(drag).type;
    if (type !== 'lp' && type !== 'hp') store.set(cellKey(drag, 'gain'), Math.round(yToGain(((e.clientY - r.top) / r.height) * H, H, RANGE) * 10) / 10);
    if (!queued) { queued = true; requestAnimationFrame(() => { queued = false; draw(); drawBands(); }); }
  });
  const stop = () => { if (drag !== null) { drag = null; drawDetail(); } };
  svg.addEventListener('pointerup', stop);
  svg.addEventListener('pointercancel', stop);
  svg.addEventListener('wheel', (e) => {
    e.preventDefault();
    store.set(cellKey(selected, 'q'), Math.round(Math.max(0.1, Math.min(100, cell(selected).q * Math.exp(-e.deltaY / 400))) * 100) / 100);
  }, { passive: false });
  svg.addEventListener('dblclick', (e) => {
    const p = e.target.closest('.sb-eq2-point');
    if (p) store.set(cellKey(Number(p.dataset.cell), 'on'), !cell(Number(p.dataset.cell)).on);
  });
  svg.addEventListener('keydown', (e) => {
    const p = e.target.closest('.sb-eq2-point');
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

  // ── A/B Compare app ──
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
    let queuedDetail = false;
    tabScope.add(store.watchAll((v, key) => {
      if (!key.startsWith(base()) || !key.includes('eq')) return;
      draw();
      drawBands();
      if (drag === null && !queuedDetail) {
        queuedDetail = true;
        setTimeout(() => { queuedDetail = false; if (drag === null && !document.activeElement?.closest?.('.sb-eq2-detail')) drawDetail(); }, 120);
      }
    }));
  };
  const load = async () => {
    await store.load([`${base()}eq`, `${base()}eq.ch[0].cell[*]`]);
    draw(); drawBands(); drawDetail(); watch(); drawAb();
  };
  select.addEventListener('change', () => {
    current = Number(select.value);
    try { sessionStorage.setItem('sb-eq-target', String(current)); } catch { /* storage unavailable */ }
    load();
  });
  load();
  return h('div', { class: 'sb-eq2 sb-scroll' },
    h('div', { class: 'sb-eq2-top' }, select, h('label', { class: 'sb-eq2-power' }, power, t('ui.state.on')), hasApp(ctx, 'sb.ab-compare') ? ab : null),
    h('div', { class: 'sb-eq2-graph' }, svg), bandStrip, detail);
}
