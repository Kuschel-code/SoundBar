// Six-band EQ for inputs and buses. Keep the plot and controls mounted during live edits.
import { h } from './dom.js';
import { t, enumLabel, paramLabel } from './i18n.js';
import { layoutInfo, stripName, busName } from './console.js';
import { totalResponseDb, freqToX, xToFreq, EQ_TYPES } from './eqmath.js';
import { hasApp } from './features.js';

const WIDTH = 1000, HEIGHT = 370, MIN_GAIN = -36, MAX_GAIN = 18, BANDS = 6;
const FREQ = [80, 250, 800, 2500, 6000, 12000];
const TYPES = ['lshelf', 'peak', 'peak', 'peak', 'peak', 'hshelf'];
const COLORS = ['#7FA7E8', '#5CC0B8', '#8FD16B', '#E0B050', '#E5865B', '#E27A9C'];
const SLOPES = ['12', '24', '36', '48'];
const FIELDS = ['on', 'type', 'freq', 'gain', 'q', 'slope'];
const SECTION = 'strip[0].eq.ch[0].cell[0].';
const dbTypes = new Set(['peak', 'lshelf', 'hshelf']);
const cutTypes = new Set(['lp', 'hp']);
const clamp = (value, min, max) => Math.min(max, Math.max(min, value));
const gainY = (value) => HEIGHT * (MAX_GAIN - clamp(value, MIN_GAIN, MAX_GAIN)) / (MAX_GAIN - MIN_GAIN);
const yGain = (value) => MAX_GAIN - clamp(value, 0, HEIGHT) / HEIGHT * (MAX_GAIN - MIN_GAIN);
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

function grid() {
  const lines = [];
  for (const [i, f] of [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000].entries()) {
    const x = freqToX(f, WIDTH);
    lines.push(svgEl('line', { x1: x, y1: 0, x2: x, y2: HEIGHT, class: 'sb-eq2-grid' }),
      svgEl('text', { x, y: HEIGHT + 31, 'text-anchor': 'middle', class: `sb-eq2-label${i % 3 ? ' minor' : ''}` }, f >= 1000 ? `${f / 1000}k` : String(f)));
  }
  for (const gain of [-36, -24, -12, 0, 12, 18]) {
    const y = gainY(gain);
    lines.push(svgEl('line', { x1: 0, y1: y, x2: WIDTH, y2: y, class: gain ? 'sb-eq2-grid' : 'sb-eq2-zero' }),
      svgEl('text', { x: -12, y, 'dominant-baseline': 'central', 'text-anchor': 'end', class: 'sb-eq2-label' }, gain > 0 ? `+${gain}` : String(gain)));
  }
  return svgEl('g', { 'aria-hidden': 'true' }, ...lines);
}

function slider(field, { min, max, digits, unit = '', log = false }, commit) {
  const label = paramLabel(SECTION + field);
  const range = h('input', { class: 'sb-eq2-slider', 'data-focus': field, type: 'range', min: log ? 0 : min, max: log ? 1000 : max,
    step: log ? 1 : 0.1, 'aria-label': label });
  const number = h('input', { class: 'sb-in sb-mono sb-eq2-num-in', type: 'number', min, max, step: 10 ** -digits, 'aria-label': label });
  const syncNumber = (value) => { number.value = String(decimals(value, digits)); };
  range.addEventListener('input', () => {
    const value = Number(range.value);
    const actual = decimals(log ? fromLog(value, min, max) : value, digits);
    syncNumber(actual);
    commit(field, actual);
  });
  number.addEventListener('change', () => {
    if (!number.value || !Number.isFinite(number.valueAsNumber)) return;
    const value = decimals(clamp(number.valueAsNumber, min, max), digits);
    syncNumber(value);
    commit(field, value);
  });
  return { el: h('div', { class: 'sb-eq2-row' }, h('span', { class: 'sb-eq2-lab' }, label), range,
    h('div', { class: 'sb-eq2-val' }, number, unit ? h('span', { class: 'sb-unit' }, unit) : null)),
  update(value, disabled, force) {
    range.value = String(log ? logPos(value, min, max) : value);
    if (force || document.activeElement !== number) syncNumber(value);
    range.disabled = number.disabled = disabled;
  } };
}

export function renderEq(scope, ctx) {
  const { store, eqView } = ctx;
  const { strips, buses } = layoutInfo(store, ctx.counts);
  const targets = [...strips.filter((s) => !s.removed).map((s) => ({ prefix: `strip[${s.index}].`, label: stripName(store, s) })),
    ...buses.filter((b) => !b.removed).map((b) => ({ prefix: `bus[${b.index}].`, label: busName(store, b) }))];
  if (!targets.length) return h('div', { class: 'sb-empty' }, t('ui.console.no_device'));
  let current = Math.min(eqView.target || 0, targets.length - 1), selected = eqView.band ?? 1;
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
  const commit = (field, value) => setBand(selected, field, value);
  const select = h('select', { class: 'sb-sel sb-eq2-target', 'aria-label': t('ui.nav.eq') },
    targets.map((target, i) => h('option', { value: String(i) }, target.label)));
  select.value = String(current);
  const power = h('input', { type: 'checkbox', 'aria-label': paramLabel('strip[0].eq.on') });
  power.addEventListener('change', () => store.set(`${base()}eq.on`, power.checked));

  const fill = svgEl('path', { class: 'sb-eq2-fill' });
  const curve = svgEl('path', { class: 'sb-eq2-curve', fill: 'none' });
  const guide = svgEl('line', { y1: 0, y2: HEIGHT, class: 'sb-eq2-guide' });
  const points = COLORS.map((color, band) => svgEl('g', { class: 'sb-eq2-point', 'data-cell': band, tabindex: 0, role: 'slider',
    'aria-label': `${t('ui.console.eq')} ${band + 1}`, 'aria-valuemin': 20, 'aria-valuemax': 20000 },
  svgEl('circle', { r: 28, fill: 'transparent', class: 'sb-eq2-hit' }),
  svgEl('circle', { r: 13, fill: color, class: 'sb-eq2-handle' }),
  svgEl('text', { y: 1, 'dominant-baseline': 'middle', class: 'sb-eq2-num' }, String(band + 1))));
  const svg = svgEl('svg', { viewBox: `-60 -22 ${WIDTH + 102} ${HEIGHT + 80}`, class: 'sb-eq2-svg', role: 'group', 'aria-label': t('ui.nav.eq') },
    grid(), fill, curve, guide, ...points);
  const bands = COLORS.map((color, band) => {
    const frequency = h('span', { class: 'sb-eq2-bt sb-mono' });
    const gain = h('span', { class: 'sb-eq2-bg sb-mono' });
    const button = h('button', { type: 'button', class: 'sb-eq2-band', style: { '--c': color },
      onclick: () => selectBand(band) }, h('span', { class: 'sb-eq2-dot' }, String(band + 1)), frequency, gain);
    return { button, frequency, gain };
  });
  const makeSelect = (field, values) => {
    const select = h('select', { class: 'sb-sel', 'aria-label': paramLabel(SECTION + field) },
      values.map((value) => h('option', { value }, enumLabel(SECTION + field, value))));
    select.addEventListener('change', () => commit(field, select.value));
    return select;
  };
  const type = makeSelect('type', EQ_TYPES), slope = makeSelect('slope', SLOPES);
  const slopeRow = h('label', { class: 'sb-eq2-field' }, paramLabel(SECTION + 'slope'), slope);
  const bandOn = h('input', { type: 'checkbox', 'aria-label': paramLabel(SECTION + 'on') });
  bandOn.addEventListener('change', () => commit('on', bandOn.checked));
  const frequency = slider('freq', { min: 20, max: 20000, digits: 0, unit: 'Hz', log: true }, commit);
  const gain = slider('gain', { min: MIN_GAIN, max: MAX_GAIN, digits: 1, unit: 'dB' }, commit);
  const q = slider('q', { min: 0.1, max: 100, digits: 2, log: true }, commit);
  const badge = h('span', { class: 'sb-eq2-dot' });
  const reset = h('button', { type: 'button', class: 'sb-btn', onclick: () => {
    for (const [field, value] of Object.entries({ freq: FREQ[selected], gain: 0, q: selected === 0 || selected === BANDS - 1 ? 1 : 1.41,
      type: TYPES[selected], slope: '12', on: true })) commit(field, value);
  } }, t('ui.action.reset'));
  const detail = h('section', { class: 'sb-eq2-detail' }, h('div', { class: 'sb-eq2-dhead' }, badge,
    h('label', { class: 'sb-eq2-field' }, paramLabel(SECTION + 'type'), type), slopeRow,
    h('label', { class: 'sb-eq2-on' }, bandOn, t('ui.state.on')), reset), frequency.el, gain.el, q.el);

  const rate = ctx.status.sample_rate || 48000;
  const frequencies = Array.from({ length: 241 }, (_, i) => xToFreq(i * WIDTH / 240, WIDTH));
  let frame = 0, request = 0, closed = false, drag = null;
  function sync(force = false) {
    const cells = Array.from({ length: BANDS }, (_, i) => cell(i));
    const enabled = store.get(`${base()}eq.on`, false) === true;
    power.checked = enabled;
    const path = frequencies.map((f, i) => `${(i * WIDTH / 240).toFixed(1)} ${gainY(totalResponseDb(cells, Math.min(f, rate * 0.499), rate)).toFixed(1)}`).join(' L');
    curve.setAttribute('d', `M${path}`);
    curve.classList.toggle('off', !enabled);
    fill.setAttribute('d', `M0 ${gainY(0)} L${path} L${WIDTH} ${gainY(0)} Z`);
    fill.classList.toggle('off', !enabled);
    cells.forEach((value, i) => {
      const x = freqToX(value.freq, WIDTH), y = gainY(dbTypes.has(value.type) ? value.gain : 0);
      const point = points[i], band = bands[i];
      point.setAttribute('transform', `translate(${x} ${y})`);
      point.setAttribute('aria-valuenow', String(clamp(value.freq, 20, 20000)));
      point.setAttribute('aria-valuetext', `${fmtFreq(value.freq)}, ${fmtGain(value.gain)}`);
      point.classList.toggle('sel', i === selected);
      point.classList.toggle('off', !value.on);
      band.button.setAttribute('aria-pressed', String(i === selected));
      band.button.classList.toggle('off', !value.on);
      band.frequency.textContent = fmtFreq(value.freq);
      band.gain.textContent = dbTypes.has(value.type) ? fmtGain(value.gain) : enumLabel(SECTION + 'type', value.type);
      if (i === selected) {
        guide.setAttribute('x1', String(x));
        guide.setAttribute('x2', String(x));
        guide.setAttribute('stroke', COLORS[i]);
      }
    });
    const value = cells[selected];
    detail.style.setProperty('--c', COLORS[selected]);
    badge.textContent = String(selected + 1);
    type.value = value.type;
    slope.value = value.slope;
    slope.disabled = slopeRow.hidden = !cutTypes.has(value.type);
    bandOn.checked = value.on;
    frequency.update(value.freq, false, force);
    gain.update(value.gain, !dbTypes.has(value.type), force);
    q.update(value.q, false, force);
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
    setBand(drag.band, 'freq', Math.round(xToFreq(x, WIDTH)));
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
  scope.add(() => { closed = true; cancelAnimationFrame(frame); if (drag) cancelAnimationFrame(drag.frame); drag = null; });
  const load = async () => {
    const target = base(), generation = ++request;
    sync(true);
    await store.load([`${target}eq`, `${target}eq.ch[0].cell[*]`]);
    if (!closed && request === generation) sync();
  };
  select.addEventListener('change', () => {
    if (drag) { cancelAnimationFrame(drag.frame); drag = null; }
    current = eqView.target = Number(select.value);
    load();
  });
  load();
  return h('div', { class: 'sb-eq2 sb-scroll' },
    h('div', { class: 'sb-eq2-top' }, select, h('label', { class: 'sb-eq2-power' }, power, t('ui.state.on')),
      hasApp(ctx, 'sb.ab-compare') ? h('div', { class: 'sb-row-3', role: 'group', 'aria-label': paramLabel('strip[0].eq.ab') }, abButtons) : null),
    h('div', { class: 'sb-eq2-graph' }, svg), h('div', { class: 'sb-eq2-bands' }, bands.map((band) => band.button)), detail);
}
