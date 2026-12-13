// Six-band EQ for inputs and buses. Keep the plot and controls mounted during live edits.
import { h } from './dom.js';
import { t, enumLabel, paramLabel } from './i18n.js';
import { layoutInfo, stripName, busName } from './console.js';
import { totalResponseDb, freqToX, xToFreq, parseTyped, EQ_TYPES } from './eqmath.js';
import { hasApp } from './features.js';

const MIN_GAIN = -36, MAX_GAIN = 18, BANDS = 6;
const FREQ = [80, 250, 800, 2500, 6000, 12000];
const TYPES = ['lshelf', 'peak', 'peak', 'peak', 'peak', 'hshelf'];
const SLOPES = ['12', '24', '36', '48'];
const FIELDS = ['on', 'type', 'freq', 'gain', 'q', 'slope'];
const SECTION = 'strip[0].eq.ch[0].cell[0].';
const dbTypes = new Set(['peak', 'lshelf', 'hshelf']);
const cutTypes = new Set(['lp', 'hp']);
const clamp = (value, min, max) => Math.min(max, Math.max(min, value));
const logPos = (value, min, max) => Math.round(Math.log(clamp(value, min, max) / min) / Math.log(max / min) * 1000);
const fromLog = (position, min, max) => min * (max / min) ** (position / 1000);
const decimals = (value, digits) => Number(value.toFixed(digits));
const fmtFreq = (freq) => freq >= 1000 ? `${decimals(freq / 1000, 2)} kHz` : `${Math.round(freq)} Hz`;
const fmtGain = (gain) => `${gain > 0 ? '+' : ''}${gain.toFixed(1)} dB`;

function svgEl(tag, attrs, ...children) {
  const el = document.createElementNS('http://www.w3.org/2000/svg', tag);
  for (const [k, v] of Object.entries(attrs)) el.setAttribute(k, String(v));
  el.append(...children);
  return el;
}

function grid(width, height, gainY) {
  const lines = [];
  const frequencies = width < 420 ? [20, 100, 1000, 10000, 20000] : [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000];
  for (const f of frequencies) {
    const x = freqToX(f, width);
    lines.push(svgEl('line', { x1: x, y1: 0, x2: x, y2: height, class: 'sb-eq2-grid' }),
      svgEl('text', { x, y: height + 21, 'text-anchor': 'middle', class: 'sb-eq2-label' }, f >= 1000 ? `${f / 1000}k` : String(f)));
  }
  for (const gain of [-36, -24, -12, 0, 12, 18]) {
    const y = gainY(gain);
    lines.push(svgEl('line', { x1: 0, y1: y, x2: width, y2: y, class: gain ? 'sb-eq2-grid' : 'sb-eq2-zero' }),
      svgEl('text', { x: -9, y, 'dominant-baseline': 'central', 'text-anchor': 'end', class: 'sb-eq2-label' }, gain > 0 ? `+${gain}` : String(gain)));
  }
  return lines;
}

// A rotary dial with an invisible range input on top (drag, wheel, keyboard); log scale for frequency and Q.
function dial(band, field, { min, max, digits, log = false, def, fmt }, commit) {
  const label = paramLabel(SECTION + field);
  const tick = h('i');
  const range = h('input', { class: 'sb-eq3-in', 'data-focus': `${field}-${band}`, type: 'range', min: 0, max: 1000, step: 1, 'aria-label': `${label} ${band + 1}` });
  const value = h('input', { class: 'sb-eq3-dv sb-mono', type: 'text', inputmode: 'decimal', autocomplete: 'off', spellcheck: false,
    'aria-label': `${label} ${band + 1}` });
  let shown = '';
  // Exact value: type it and press Enter (or leave the field); Esc puts the old value back.
  value.addEventListener('focus', () => value.select());
  value.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') value.blur();
    else if (e.key === 'Escape') { value.value = shown; value.blur(); }
  });
  value.addEventListener('blur', () => { value.value = shown; });
  value.addEventListener('change', () => {
    const n = parseTyped(value.value);
    if (n === null) value.value = shown;
    else commit(band, field, decimals(clamp(n, min, max), digits));
  });
  const toValue = (position) => decimals(log ? fromLog(position, min, max) : min + (max - min) * position / 1000, digits);
  const toPosition = (v) => log ? logPos(v, min, max) : Math.round((clamp(v, min, max) - min) / (max - min) * 1000);
  range.addEventListener('input', () => commit(band, field, toValue(Number(range.value))));
  range.addEventListener('dblclick', () => commit(band, field, def));
  range.addEventListener('wheel', (event) => {
    event.preventDefault();
    commit(band, field, toValue(clamp(Number(range.value) + (event.deltaY < 0 ? 12 : -12), 0, 1000)));
  }, { passive: false });
  return { el: h('div', { class: 'sb-eq3-knob' }, h('div', { class: 'sb-eq3-face' }, tick, range),
    h('span', { class: 'sb-eq3-dl' }, label.split(/[ (]/)[0]), value),
  update(v, disabled) {
    const position = toPosition(v);
    range.value = String(position);
    range.disabled = disabled;
    range.setAttribute('aria-valuetext', fmt(v));
    tick.style.transform = `rotate(${(-135 + position * 0.27).toFixed(1)}deg)`;
    shown = fmt(v);
    if (document.activeElement !== value) value.value = shown;
    value.disabled = disabled;
  } };
}

export function renderEq(scope, ctx) {
  const { store, eqView } = ctx;
  const { strips, buses } = layoutInfo(store, ctx.counts);
  const targets = [...strips.filter((s) => !s.removed).map((s) => ({ prefix: `strip[${s.index}].`, label: stripName(store, s) })),
    ...buses.filter((b) => !b.removed).map((b) => ({ prefix: `bus[${b.index}].`, label: busName(store, b) }))];
  if (!targets.length) return h('div', { class: 'sb-empty' }, t('ui.console.no_device'));
  let current = Math.max(0, targets.findIndex((target) => target.prefix === eqView.target)), selected = eqView.band ?? 1;
  const memories = eqView.memories ??= new Map();
  const base = () => targets[current].prefix;
  const cellKey = (band, field) => `${base()}eq.ch[0].cell[${band}].${field}`;
  const cell = (band) => ({
    on: store.get(cellKey(band, 'on'), true), type: store.get(cellKey(band, 'type'), TYPES[band]),
    freq: Number(store.get(cellKey(band, 'freq'), FREQ[band])), gain: Number(store.get(cellKey(band, 'gain'), 0)),
    q: Number(store.get(cellKey(band, 'q'), band === 0 || band === BANDS - 1 ? 1 : 1.41)),
    slope: store.get(cellKey(band, 'slope'), '12'),
  });
  const setBand = (band, field, value) => {
    const key = cellKey(band, field);
    if (store.get(key) !== value) store.setLive(key, value);
  };
  const commit = (band, field, value) => { if (band !== selected) selectBand(band); setBand(band, field, value); };
  const listed = targets.map((target, i) => {
    const state = h('span', { class: 'sb-eq3-state' });
    const button = h('button', { type: 'button', class: 'sb-eq3-target', onclick: () => chooseTarget(i) },
      h('span', { class: 'sb-eq3-name sb-ellipsis' }, target.label), state);
    return { button, state, target };
  });
  const title = h('h2', { class: 'sb-eq3-title sb-ellipsis' });
  const power = h('input', { type: 'checkbox', class: 'sb-eq3-sw', role: 'switch', 'aria-label': paramLabel('strip[0].eq.on') });
  power.addEventListener('change', () => store.set(`${base()}eq.on`, power.checked));

  let width = 900, height = 340;
  const gainY = (value) => height * (MAX_GAIN - clamp(value, MIN_GAIN, MAX_GAIN)) / (MAX_GAIN - MIN_GAIN);
  const yGain = (value) => MAX_GAIN - clamp(value, 0, height) / height * (MAX_GAIN - MIN_GAIN);
  const axes = svgEl('g', { 'aria-hidden': 'true' });
  const fill = svgEl('path', { class: 'sb-eq2-fill' });
  const curve = svgEl('path', { class: 'sb-eq2-curve', fill: 'none' });
  const guide = svgEl('line', { y1: 0, class: 'sb-eq2-guide' });
  const points = TYPES.map((_, band) => svgEl('g', { class: 'sb-eq2-point', 'data-cell': band, tabindex: 0, role: 'slider',
    'aria-label': `${t('ui.console.eq')} ${band + 1}`, 'aria-valuemin': 20, 'aria-valuemax': 20000 },
  svgEl('circle', { r: 16, fill: 'transparent', class: 'sb-eq2-hit' }),
  svgEl('circle', { r: 9, class: 'sb-eq2-handle' }),
  svgEl('text', { y: 1, 'dominant-baseline': 'middle', class: 'sb-eq2-num' }, String(band + 1))));
  const svg = svgEl('svg', { class: 'sb-eq2-svg', role: 'group', 'aria-label': t('ui.nav.eq') },
    axes, fill, curve, guide, ...points);
  const makeSelect = (band, field, values) => {
    const select = h('select', { class: 'sb-sel', 'aria-label': `${paramLabel(SECTION + field)} ${band + 1}` },
      values.map((value) => h('option', { value }, enumLabel(SECTION + field, value))));
    select.addEventListener('change', () => commit(band, field, select.value));
    return select;
  };
  const bands = TYPES.map((_, band) => {
    const type = makeSelect(band, 'type', EQ_TYPES);
    const on = h('input', { type: 'checkbox', class: 'sb-eq3-sw', role: 'switch', 'aria-label': `${paramLabel(SECTION + 'on')} ${band + 1}` });
    on.addEventListener('change', () => commit(band, 'on', on.checked));
    const knobs = {
      freq: dial(band, 'freq', { min: 20, max: 20000, digits: 0, log: true, def: FREQ[band], fmt: fmtFreq }, commit),
      gain: dial(band, 'gain', { min: MIN_GAIN, max: MAX_GAIN, digits: 1, def: 0, fmt: (v) => `${v > 0 ? '+' : ''}${v.toFixed(1)}` }, commit),
      q: dial(band, 'q', { min: 0.1, max: 100, digits: 2, log: true, def: band === 0 || band === BANDS - 1 ? 1 : 1.41, fmt: (v) => v.toFixed(1) }, commit),
    };
    const slopes = SLOPES.map((value) => h('button', { type: 'button', class: 'sb-eq3-seg', onclick: () => commit(band, 'slope', value) }, value));
    const slopeBox = h('div', { class: 'sb-eq3-slope' },
      h('span', { class: 'sb-eq3-dl' }, paramLabel(SECTION + 'slope')), h('div', { class: 'sb-eq3-segs', role: 'group' }, slopes));
    const card = h('section', { class: 'sb-eq3-card', 'data-band': String(band), 'aria-label': `${t('ui.console.eq')} ${band + 1}` },
      h('div', { class: 'sb-eq3-head' }, h('span', { class: 'sb-eq2-dot' }, String(band + 1)),
        h('b', { class: 'sb-eq3-bn' }, `${t('ui.console.eq')} ${band + 1}`), on),
      h('label', { class: 'sb-eq3-field' }, h('span', { class: 'sb-eq3-dl' }, paramLabel(SECTION + 'type')), type),
      h('div', { class: 'sb-eq3-knobs' }, knobs.freq.el, knobs.gain.el, knobs.q.el), slopeBox);
    card.addEventListener('pointerdown', () => { if (selected !== band) selectBand(band); });
    return { card, type, on, knobs, slopes, slopeBox };
  });
  const reset = h('button', { type: 'button', class: 'sb-btn', onclick: () => {
    for (let band = 0; band < BANDS; band++)
      for (const [field, value] of Object.entries({ freq: FREQ[band], gain: 0, q: band === 0 || band === BANDS - 1 ? 1 : 1.41,
        type: TYPES[band], slope: '12', on: true })) setBand(band, field, value);
  } }, t('ui.action.reset'));

  const frequencies = Array.from({ length: 241 }, (_, i) => xToFreq(i, 240));
  let frame = 0, request = 0, closed = false, drag = null;
  function resize(w, h) {
    width = Math.max(120, w - 61);
    height = Math.max(105, h - 53);
    svg.setAttribute('viewBox', `-36 -18 ${width + 61} ${height + 53}`);
    axes.replaceChildren(...grid(width, height, gainY));
    guide.setAttribute('y2', String(height));
    schedule();
  }
  const observer = new ResizeObserver(([entry]) => resize(entry.contentRect.width, entry.contentRect.height));
  observer.observe(svg);
  resize(961, 393);
  function sync(force = false) {
    const rate = ctx.status.sample_rate || 48000;
    const cells = Array.from({ length: BANDS }, (_, i) => cell(i));
    const enabled = store.get(`${base()}eq.on`, false) === true;
    power.checked = enabled;
    const path = frequencies.map((f, i) => `${(i * width / 240).toFixed(1)} ${gainY(totalResponseDb(enabled ? cells : [], Math.min(f, rate * 0.499), rate)).toFixed(1)}`).join(' L');
    curve.setAttribute('d', `M${path}`);
    curve.classList.toggle('off', !enabled);
    fill.setAttribute('d', `M0 ${gainY(0)} L${path} L${width} ${gainY(0)} Z`);
    fill.classList.toggle('off', !enabled);
    cells.forEach((value, i) => {
      const x = freqToX(value.freq, width), y = gainY(dbTypes.has(value.type) ? value.gain : 0);
      const point = points[i], band = bands[i];
      point.setAttribute('transform', `translate(${x} ${y})`);
      point.setAttribute('aria-valuenow', String(clamp(value.freq, 20, 20000)));
      point.setAttribute('aria-valuetext', `${fmtFreq(value.freq)}, ${fmtGain(value.gain)}`);
      point.classList.toggle('sel', i === selected);
      point.classList.toggle('off', !value.on);
      band.card.classList.toggle('sel', i === selected);
      band.card.classList.toggle('off', !value.on);
      if (force || document.activeElement !== band.type) band.type.value = value.type;
      band.on.checked = value.on;
      band.knobs.freq.update(value.freq, false);
      band.knobs.gain.update(value.gain, !dbTypes.has(value.type));
      band.knobs.q.update(value.q, false);
      band.slopeBox.classList.toggle('na', !cutTypes.has(value.type));
      band.slopes.forEach((button) => button.setAttribute('aria-pressed', String(button.textContent === String(value.slope))));
      band.slopes.forEach((button) => { button.disabled = !cutTypes.has(value.type); });
      if (i === selected) {
        guide.setAttribute('x1', String(x));
        guide.setAttribute('x2', String(x));
      }
    });
    title.textContent = targets[current].label;
    listed.forEach((item, i) => {
      item.button.setAttribute('aria-pressed', String(i === current));
      const on = store.get(`${item.target.prefix}eq.on`, undefined);
      item.state.textContent = on === undefined ? '' : t(on ? 'ui.state.on' : 'ui.state.off').toLowerCase();
    });
    drawAb();
  }
  function schedule() {
    if (frame) return;
    frame = requestAnimationFrame(() => { frame = 0; sync(); });
  }
  function selectBand(band) {
    eqView.band = selected = band;
    sync(true);
  }
  const pointFor = (event) => event.target.closest('.sb-eq2-point');
  svg.addEventListener('pointerdown', (event) => {
    const point = pointFor(event);
    if (!point || event.button !== 0 || drag) return;
    selectBand(Number(point.dataset.cell));
    drag = { id: event.pointerId, band: selected, point, frame: 0, position: null };
    point.setPointerCapture(event.pointerId);
  });
  const writeDrag = () => {
    if (!drag?.position) return;
    const { x, y } = drag.position;
    setBand(drag.band, 'freq', Math.round(xToFreq(x, width)));
    if (dbTypes.has(cell(drag.band).type)) setBand(drag.band, 'gain', decimals(yGain(y), 1));
  };
  svg.addEventListener('pointermove', (event) => {
    if (drag?.id !== event.pointerId) return;
    const transform = svg.getScreenCTM();
    if (!transform) return;
    drag.position = new DOMPoint(event.clientX, event.clientY).matrixTransform(transform.inverse());
    if (!drag.frame) drag.frame = requestAnimationFrame(() => { drag.frame = 0; writeDrag(); });
  });
  const stop = (event) => {
    if (drag?.id !== event.pointerId) return;
    cancelAnimationFrame(drag.frame);
    if (event.type === 'pointerup') writeDrag();
    drag = null;
  };
  for (const name of ['pointerup', 'pointercancel', 'lostpointercapture']) svg.addEventListener(name, stop);
  svg.addEventListener('wheel', (event) => {
    const point = pointFor(event);
    if (!point) return;
    event.preventDefault();
    const band = Number(point.dataset.cell);
    if (band !== selected) selectBand(band);
    const value = clamp(cell(band).q * Math.exp(-event.deltaY / 400), 0.1, 100);
    setBand(band, 'q', decimals(value, 2));
  }, { passive: false });
  svg.addEventListener('dblclick', (event) => {
    const point = pointFor(event);
    if (point) { const band = Number(point.dataset.cell); setBand(band, 'on', !cell(band).on); }
  });
  svg.addEventListener('focusin', (event) => { const point = pointFor(event); if (point) selectBand(Number(point.dataset.cell)); });
  svg.addEventListener('keydown', (event) => {
    const point = pointFor(event);
    if (!point) return;
    const band = Number(point.dataset.cell), value = cell(band);
    if (event.key === 'ArrowLeft' || event.key === 'ArrowRight')
      setBand(band, 'freq', clamp(Math.round(value.freq * (event.key === 'ArrowRight' ? 1.06 : 1 / 1.06)), 20, 20000));
    else if ((event.key === 'ArrowUp' || event.key === 'ArrowDown') && dbTypes.has(value.type))
      setBand(band, 'gain', decimals(clamp(value.gain + (event.shiftKey ? 3 : 0.5) * (event.key === 'ArrowUp' ? 1 : -1), MIN_GAIN, MAX_GAIN), 1));
    else if (event.key === ' ' || event.key === 'Enter') setBand(band, 'on', !value.on);
    else return;
    event.preventDefault();
  });

  const abKeys = () => [`${base()}eq.on`, ...Array.from({ length: BANDS }, (_, i) => FIELDS.map((f) => cellKey(i, f))).flat()];
  const abButtons = ['a', 'b'].map((slot) => h('button', { type: 'button', class: 'sb-btn', onclick: () => {
    const mem = memories.get(base()) || { active: 'a' };
    if (mem.active === slot) return;
    mem[mem.active] = Object.fromEntries(abKeys().map((key) => [key, store.get(key)]));
    mem.active = slot;
    memories.set(base(), mem);
    for (const [key, value] of Object.entries(mem[slot] || {})) if (value !== undefined) store.set(key, value);
    drawAb();
  } }, slot.toUpperCase()));
  function drawAb() {
    const active = memories.get(base())?.active || 'a';
    abButtons.forEach((button) => button.setAttribute('aria-pressed', String(button.textContent.toLowerCase() === active)));
  }
  scope.add(store.watchAll((value, key) => { if (key.startsWith(`${base()}eq.`)) schedule(); }));
  scope.add(ctx.onDevices(schedule));
  scope.add(() => { closed = true; observer.disconnect(); cancelAnimationFrame(frame); if (drag) cancelAnimationFrame(drag.frame); drag = null; });
  const load = async () => {
    const target = base(), generation = ++request;
    sync(true);
    await store.load([`${target}eq`, `${target}eq.ch[0].cell[*]`]);
    if (!closed && request === generation) sync();
  };
  function chooseTarget(index) {
    if (drag) { cancelAnimationFrame(drag.frame); drag = null; }
    current = index;
    eqView.target = base();
    load();
  }
  load();
  return h('div', { class: 'sb-eq2 sb-eq3 sb-scroll' },
    h('aside', { class: 'sb-eq3-list', 'aria-label': t('ui.console.channels') },
      h('div', { class: 'sb-eq3-cap' }, t('ui.console.channels')), listed.map((item) => item.button)),
    h('section', { class: 'sb-eq3-main', 'aria-label': t('ui.nav.eq') },
      h('div', { class: 'sb-eq3-bar' }, title,
        hasApp(ctx, 'sb.ab-compare') ? h('div', { class: 'sb-row-3', role: 'group', 'aria-label': paramLabel('strip[0].eq.ab') }, abButtons) : null,
        reset, h('label', { class: 'sb-eq3-power' }, t('ui.nav.eq'), power)),
      h('div', { class: 'sb-eq2-graph' }, svg)),
    h('div', { class: 'sb-eq3-cards' }, bands.map((band) => band.card)));
}
