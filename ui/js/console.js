// The three console designs (docs/design/README.md): A channel strips, B matrix, C focus.
// Chosen on the welcome screen and in the settings (ui.console_design); all share the same controls.

import { paramRows } from './forms.js';
import { h, Scope } from './dom.js';
import { t, tp, enumLabel, paramLabel } from './i18n.js';
import { fader, levelBar, toggle, meter, fmtDb } from './controls.js';
import { deviceLabel } from './devicelabels.js';
import { hasApp } from './features.js';

export function layoutInfo(store, counts) {
  const strips = [], buses = [];
  let hw = 0, vin = 0, a = 0, b = 0;
  for (let s = 0; s < counts.strips; s++) {
    const type = store.get(`strip[${s}].type`, 'hardware');
    const virtual = type === 'virtual';
    const n = virtual ? ++vin : ++hw;
    strips.push({ index: s, type, virtual, number: n });
  }
  for (let i = 0; i < counts.buses; i++) {
    const type = store.get(`bus[${i}].type`, 'hardware');
    const short = type === 'virtual' ? 'B' + ++b : 'A' + ++a;
    buses.push({ index: i, type, short });
  }
  return { strips, buses };
}

export function stripName(store, s) {
  const label = store.get(`strip[${s.index}].label`, '');
  if (label) return label;
  return s.virtual ? t('ui.console.virtual_default', { n: s.number }) : t('ui.console.input_default', { n: s.number });
}

export function busName(store, b) {
  const label = store.get(`bus[${b.index}].label`, '');
  return label ? `${b.short} · ${label}` : b.short;
}

// Shared meter registry: the app polls "meters" and calls update().
export class MeterHub {
  constructor() { this.strips = new Map(); this.buses = new Map(); this.other = new Set(); }
  onData(fn) { this.other.add(fn); return () => this.other.delete(fn); }
  add(kind, index, ch, m) {
    const map = kind === 'strip' ? this.strips : this.buses;
    const key = index + ':' + ch;
    if (!map.has(key)) map.set(key, new Set());
    map.get(key).add(m);
    return () => map.get(key)?.delete(m);
  }
  update(data) {
    const now = performance.now();
    const apply = (map, list) => {
      for (const [key, set] of map) {
        const [i, c] = key.split(':').map(Number);
        const db = list?.[i]?.[c] ?? -144;
        for (const m of set) m.update(db, now);
      }
    };
    apply(this.strips, data.strips);
    apply(this.buses, data.buses);
    for (const fn of this.other) fn(data);
  }
}

function meters(scope, hub, kind, index, channels = 2) {
  const wrap = h('div', { class: 'sb-meters' });
  for (let c = 0; c < channels; c++) {
    const m = meter();
    wrap.append(m.el);
    scope.add(hub.add(kind, index, c, m));
  }
  return wrap;
}

function bind(scope, control) {
  scope.add(control.dispose);
  return control.el;
}

function routeButtons(scope, store, s, buses) {
  const row = h('div', { class: 'sb-routes', role: 'group', 'aria-label': t('ui.console.bus_assignment') });
  for (const b of buses)
    row.append(bind(scope, toggle(store, `strip[${s.index}].route[${b.index}]`, b.short, { title: `${t('ui.console.bus_assignment')}: ${busName(store, b)}` })));
  return row;
}

// Dynamics and pan as compact bars (single knobs 0 … 10 like the original).
function dynBars(scope, store, s) {
  const k = (p) => `strip[${s.index}].${p}`;
  return [
    bind(scope, levelBar(store, k('gate.amount'), { min: 0, max: 10, def: 0, unit: '', label: t('ui.console.gate') })),
    bind(scope, levelBar(store, k('comp.amount'), { min: 0, max: 10, def: 0, unit: '', label: t('ui.console.comp') })),
    bind(scope, levelBar(store, k('pan.x'), { min: -0.5, max: 0.5, def: 0, unit: '', dec: 2, label: t('ui.console.pan') })),
  ];
}

// Full channel processing for the inspector (B) and the focus view (C).
function dspPanel(scope, store, s, ctx) {
  const k = (p) => `strip[${s.index}].${p}`;
  const cells = [0, 1, 2, 3, 4, 5].map((c) => {
    const base = k(`eq.ch[0].cell[${c}].`);
    return h('div', { class: 'sb-eq-cell' },
      bind(scope, levelBar(store, base + 'gain', { min: -36, max: 18, def: 0, label: `${t('ui.console.eq')} ${c + 1}` })),
      bind(scope, levelBar(store, base + 'freq', { min: 20, max: 20000, def: [80, 250, 800, 2500, 6000, 12000][c], unit: 'Hz', dec: 0, label: paramLabel(base + 'freq') })));
  });
  return h('div', { class: 'sb-dsp' },
    bind(scope, levelBar(store, k('in.trim'), { min: -24, max: 24, def: 0, label: paramLabel(k('in.trim')) })),
    ...dynBars(scope, store, s),
    bind(scope, levelBar(store, k('limit'), { min: -40, max: 12, def: 12, label: t('ui.console.limit') })),
    h('div', { class: 'sb-row-3' }, h('span', { class: 'sb-label' }, t('ui.console.eq')),
      bind(scope, toggle(store, k('eq.on'), t('ui.state.on'), { title: paramLabel(k('eq.on')) }))),
    h('div', { class: 'sb-eq' }, cells),
    ctx ? moreDsp(scope, ctx, s) : null);
}

// Further strip modules (FX sends, 3-band EQ, karaoke, voice modeler, Intellipan), built on first open.
function moreDsp(scope, ctx, s) {
  const d = h('details', { class: 'sb-more' }, h('summary', null, t('ui.console.more')));
  let built = false;
  d.addEventListener('toggle', () => {
    if (!d.open || built) return;
    built = true;
    const k = (p) => `strip[${s.index}].${p}`;
    const groups = [k('send'), k('eq3'), k('karaoke'), k('voice'), k('ip_color'), k('ip_mod'), k('pan')];
    // Tools of the optional apps appear when the app is installed.
    if (hasApp(ctx, 'sb.voice-tools')) groups.push(k('deesser'), k('expander'), k('exciter'), k('saturation'));
    if (hasApp(ctx, 'sb.loudness')) groups.push(k('loudnorm'));
    if (hasApp(ctx, 'sb.ducking')) groups.push(k('duck'));
    if (hasApp(ctx, 'sb.ai-denoise')) groups.push(k('ai_denoise'));
    d.append(paramRows(scope, ctx, groups, { arrays: true, exclude: [k('pan.x'), k('duck.source')] }));
    if (hasApp(ctx, 'sb.ducking')) d.append(triggerRow(scope, ctx, k('duck.source'), s.index));
  });
  return d;
}

// Which channel triggers the ducking: "1" … "n" (counted over all channels), empty = none.
function triggerRow(scope, ctx, key, self) {
  const { store } = ctx;
  const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel(key.replace(/^strip\[\d+\]/, 'strip[]')) },
    h('option', { value: '' }, t('ui.console.no_device')),
    ctx.strips.filter((x) => x.index !== self).map((x) => h('option', { value: String(x.index + 1) }, stripName(store, x))));
  sel.value = String(store.get(key, '') || '');
  sel.addEventListener('change', () => store.set(key, sel.value));
  scope.add(store.watch(key, (v) => { sel.value = String(v || ''); }));
  return h('div', { class: 'sb-set-row' }, h('div', { class: 'sb-set-label' }, paramLabel(key.replace(/^strip\[\d+\]/, 'strip[]'))), h('div', { class: 'sb-set-ctl' }, sel));
}

export function deviceSelect(scope, store, key, devices, dir, { allowDefault = false } = {}) {
  const sel = h('select', { class: 'sb-sel', 'aria-label': t('ui.console.device') });
  const fill = () => {
    sel.replaceChildren(h('option', { value: '' }, allowDefault ? t('ui.console.default_device') : t('ui.console.no_device')));
    const list = devices.filter((x) => x.dir === dir);
    const option = (d) => h('option', { value: d.id }, deviceLabel(d) + (d.default ? ' *' : ''));
    const programs = list.filter((d) => d.kind === 'program');
    const hardware = list.filter((d) => d.kind !== 'program');
    // Running programs first, then everything else that is installed on this PC.
    const ordered = [...programs.filter((d) => d.bus === 'running'), ...programs.filter((d) => d.bus !== 'running')];
    if (programs.length === 0) sel.append(...hardware.map(option));
    else sel.append(h('optgroup', { label: t('ui.console.group_devices') }, hardware.map(option)), h('optgroup', { label: t('ui.console.group_programs') }, ordered.map(option)));
    const cur = store.get(key, '');
    if (cur && ![...sel.options].some((o) => o.value === cur)) sel.append(h('option', { value: cur }, cur));
    sel.value = cur;
  };
  fill();
  sel.addEventListener('change', () => store.set(key, sel.value));
  scope.add(store.watch(key, () => { sel.value = store.get(key, ''); }));
  return sel;
}

// ─── A: channel strips side by side, click one to set it up ─────────────────

// Compact card: name, level meter + fader, mute/solo. A click anywhere on the card selects it.
function stripCard(scope, ctx, kind, item, select) {
  const { store, hub } = ctx;
  const isStrip = kind === 'strip';
  const k = (p) => `${kind}[${item.index}].${p}`;
  const name = isStrip ? stripName(store, item) : busName(store, item);
  const f = fader(store, k('gain'), { label: `${name} · ${t('ui.console.fader')}` });
  scope.add(f.dispose);
  const lufs = !isStrip && hasApp(ctx, 'sb.loudness') ? h('div', { class: 'sb-mono sb-lufs', title: 'LUFS' }, '– LUFS') : null;
  if (lufs) scope.add(hub.onData((d) => { const v = d.lufs?.buses?.[item.index]; lufs.textContent = v > -100 ? `${v.toFixed(1)} LUFS` : '– LUFS'; }));
  const card = h('section', { class: 'sb-strip ' + (isStrip ? 'sb-in' : 'sb-bus'), 'aria-label': name, tabindex: 0 },
    h('button', { type: 'button', class: 'sb-strip-name sb-ellipsis', title: name, onclick: () => select(kind, item.index) }, name),
    h('div', { class: 'sb-fader-row' }, f.el, meters(scope, hub, kind, item.index, isStrip ? ctx.stripChannels(item.index) : 2)),
    f.valueEl,
    lufs,
    h('div', { class: 'sb-row-3' },
      bind(scope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
      isStrip ? bind(scope, toggle(store, k('solo'), 'S', { cls: 'sb-s', title: t('ui.console.solo') })) : null));
  card.addEventListener('pointerdown', () => select(kind, item.index), true);
  card.addEventListener('keydown', (e) => { if (e.key === 'Enter' && e.target === card) select(kind, item.index); });
  return card;
}

// Everything about one input channel: device, where it goes, level and modules.
function stripInspector(scope, ctx, s) {
  const { store, buses } = ctx;
  const k = (p) => `strip[${s.index}].${p}`;
  return [
    h('h2', { class: 'sb-insp-title' }, stripName(store, s)),
    h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')), deviceSelect(scope, store, k('in.device'), ctx.devices, 'in')),
    h('div', { class: 'sb-label' }, t('ui.console.bus_assignment')),
    routeButtons(scope, store, s, buses),
    bind(scope, levelBar(store, k('gain'), { label: t('ui.console.fader') })),
    bind(scope, levelBar(store, k('pan.x'), { min: -0.5, max: 0.5, def: 0, unit: '', dec: 2, label: t('ui.console.pan') })),
    h('div', { class: 'sb-row-3' },
      bind(scope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
      bind(scope, toggle(store, k('solo'), 'S', { cls: 'sb-s', title: t('ui.console.solo') })),
      bind(scope, toggle(store, k('mono'), 'Mo', { title: t('ui.console.mono') }))),
    h('div', { class: 'sb-label' }, t('ui.console.modules')),
    dspPanel(scope, store, s, ctx),
  ];
}

// An output bus: device, level and the usual bus settings.
function busInspector(scope, ctx, b) {
  const { store } = ctx;
  const k = (p) => `bus[${b.index}].${p}`;
  const mono = h('select', { class: 'sb-sel', 'aria-label': paramLabel(k('mono')) },
    ['off', 'mono', 'swap'].map((v) => h('option', { value: v }, enumLabel(k('mono'), v))));
  mono.value = store.get(k('mono'), 'off');
  mono.addEventListener('change', () => store.set(k('mono'), mono.value));
  scope.add(store.watch(k('mono'), (v) => { mono.value = v; }));
  const out = [
    h('h2', { class: 'sb-insp-title' }, busName(store, b)),
    b.type !== 'virtual'
      ? h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')),
        deviceSelect(scope, store, k('out.device'), ctx.devices, 'out', { allowDefault: b.index === 0 }))
      : null,
    bind(scope, levelBar(store, k('gain'), { label: t('ui.console.fader') })),
    h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, paramLabel(k('mono'))), mono),
    h('div', { class: 'sb-row-3' }, bind(scope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') }))),
    paramRows(scope, ctx, [k('mode'), k('limit'), k('delay')]),
  ];
  return out;
}

function groupA(title, items) {
  if (items.length === 0) return null;
  return h('section', { class: 'sb-group', 'aria-label': title }, h('div', { class: 'sb-label sb-group-title' }, title), h('div', { class: 'sb-group-items' }, items));
}

function designA(scope, ctx) {
  const { strips, buses } = ctx;
  let sel = strips.length ? { kind: 'strip', index: strips[0].index } : buses.length ? { kind: 'bus', index: buses[0].index } : null;
  const inspector = h('aside', { class: 'sb-inspector sb-scroll', 'aria-label': t('ui.console.inspector') });
  const inspScope = new Scope();
  scope.add(() => inspScope.dispose());
  const cards = new Map();
  const drawInspector = () => {
    inspScope.dispose();
    inspector.replaceChildren();
    if (!sel) return;
    const item = sel.kind === 'strip' ? strips.find((x) => x.index === sel.index) : buses.find((x) => x.index === sel.index);
    if (item) inspector.replaceChildren(...(sel.kind === 'strip' ? stripInspector(inspScope, ctx, item) : busInspector(inspScope, ctx, item)).filter(Boolean));
  };
  const select = (kind, index) => {
    if (sel && sel.kind === kind && sel.index === index) return;
    sel = { kind, index };
    for (const [key, el] of cards) el.classList.toggle('sel', key === `${kind}:${index}`);
    drawInspector();
  };
  const make = (kind, item) => {
    const el = stripCard(scope, ctx, kind, item, select);
    cards.set(`${kind}:${item.index}`, el);
    if (sel && sel.kind === kind && sel.index === item.index) el.classList.add('sel');
    return el;
  };
  drawInspector();
  return h('div', { class: 'sb-console sb-design-a' },
    h('div', { class: 'sb-strips-row sb-scroll' },
      groupA(t('ui.console.hardware_inputs'), strips.filter((s) => !s.virtual).map((s) => make('strip', s))),
      groupA(t('ui.console.virtual_inputs'), strips.filter((s) => s.virtual).map((s) => make('strip', s))),
      h('div', { class: 'sb-group-sep', 'aria-hidden': 'true' }),
      groupA(t('ui.console.outputs_a'), buses.filter((b) => b.type !== 'virtual').map((b) => make('bus', b))),
      groupA(t('ui.console.virtual_outputs_b'), buses.filter((b) => b.type === 'virtual').map((b) => make('bus', b)))),
    inspector);
}

// ─── B: matrix ───────────────────────────────────────────────────────────────

function designB(scope, ctx) {
  const { store, hub, strips, buses } = ctx;
  let selected = 0;
  const inspector = h('aside', { class: 'sb-inspector sb-scroll', 'aria-label': t('ui.console.inspector') });
  const inspScope = new Scope();
  scope.add(() => inspScope.dispose());

  const renderInspector = () => {
    inspScope.dispose();
    const s = strips[selected];
    if (!s) return;
    const k = (p) => `strip[${s.index}].${p}`;
    inspector.replaceChildren(
      h('div', { class: 'sb-label' }, t('ui.console.inspector')),
      h('h2', { class: 'sb-insp-title' }, stripName(store, s)),
      h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')),
        deviceSelect(inspScope, store, k('in.device'), ctx.devices, 'in')),
      bind(inspScope, levelBar(store, k('gain'), { label: t('ui.console.fader') })),
      h('div', { class: 'sb-label' }, t('ui.console.matrix_level')),
      ...buses.map((b) => bind(inspScope, levelBar(store, `${k('layer')}[${b.index}]`, { label: busName(store, b) }))),
      h('div', { class: 'sb-label' }, t('ui.console.modules')),
      dspPanel(inspScope, store, s, ctx),
      h('div', { class: 'sb-row-3' },
        bind(inspScope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
        bind(inspScope, toggle(store, k('solo'), 'S', { cls: 'sb-s', title: t('ui.console.solo') })),
        bind(inspScope, toggle(store, k('mono'), 'Mo', { title: t('ui.console.mono') }))));
  };

  const head = h('tr', null, h('th', { scope: 'col', class: 'sb-label' }, t('ui.console.channels')),
    buses.map((b) => h('th', { scope: 'col', class: 'sb-mono' }, b.short)));
  const rows = strips.map((s, i) => {
    const name = h('button', { type: 'button', class: 'sb-row-name sb-ellipsis', onclick: () => { selected = i; renderInspector(); },
      'aria-label': `${stripName(store, s)} – ${t('ui.console.inspector')}` }, stripName(store, s));
    const cells = buses.map((b) => {
      const routeKey = `strip[${s.index}].route[${b.index}]`;
      const layerKey = `strip[${s.index}].layer[${b.index}]`;
      const cell = h('button', { type: 'button', class: 'sb-cell sb-mono', 'aria-pressed': 'false',
        title: `${stripName(store, s)} → ${busName(store, b)} · ${t('ui.console.hint_value')}` });
      const show = () => {
        const on = !!store.get(routeKey, false);
        const layer = Number(store.get(layerKey, 0));
        cell.setAttribute('aria-pressed', on ? 'true' : 'false');
        cell.textContent = on ? (layer === 0 ? '●' : fmtDb(layer)) : '';
      };
      cell.addEventListener('click', () => store.set(routeKey, !store.get(routeKey, false)));
      cell.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        const v = prompt(t('ui.console.enter_value') + ' (dB)', String(store.get(layerKey, 0)));
        if (v !== null && Number.isFinite(parseFloat(v))) store.set(layerKey, parseFloat(v.replace(',', '.')));
      });
      scope.add(store.watch(routeKey, show));
      scope.add(store.watch(layerKey, show));
      return h('td', null, cell);
    });
    return h('tr', null, h('th', { scope: 'row' }, h('div', { class: 'sb-row-head' }, name, meters(scope, hub, 'strip', s.index, 2))), cells);
  });
  const sums = h('tr', { class: 'sb-sums' }, h('th', { scope: 'row', class: 'sb-label' }, t('ui.console.bus_sums')),
    buses.map((b) => h('td', null, h('div', { class: 'sb-sum' },
      meters(scope, hub, 'bus', b.index, 2),
      bind(scope, toggle(store, `bus[${b.index}].mute`, 'M', { cls: 'sb-m', title: `${busName(store, b)} ${t('ui.console.mute')}` }))))));
  const faders = h('tr', null, h('th', { scope: 'row', class: 'sb-label' }, t('ui.console.fader')),
    buses.map((b) => h('td', null, bind(scope, levelBar(store, `bus[${b.index}].gain`, { label: b.short })))));
  renderInspector();
  return h('div', { class: 'sb-console sb-design-b' },
    h('div', { class: 'sb-matrix-wrap sb-scroll' }, h('table', { class: 'sb-matrix' }, h('thead', null, head), h('tbody', null, rows, sums, faders))),
    inspector);
}

// ─── C: focus ────────────────────────────────────────────────────────────────

function designC(scope, ctx) {
  const { store, hub, strips, buses } = ctx;
  let selected = 0;
  const focus = h('div', { class: 'sb-focus' });
  const focusScope = new Scope();
  scope.add(() => focusScope.dispose());
  const tabs = h('div', { class: 'sb-focus-tabs sb-scroll', role: 'tablist', 'aria-label': t('ui.console.channels') });

  const renderFocus = () => {
    focusScope.dispose();
    for (const [i, tab] of [...tabs.children].entries()) tab.setAttribute('aria-selected', i === selected ? 'true' : 'false');
    const s = strips[selected];
    const k = (p) => `strip[${s.index}].${p}`;
    const f = fader(store, k('gain'), { label: `${stripName(store, s)} · ${t('ui.console.fader')}`, height: 260 });
    focusScope.add(f.dispose);
    focus.replaceChildren(
      h('div', { class: 'sb-focus-main' },
        h('div', { class: 'sb-focus-fader' }, h('div', { class: 'sb-fader-row' }, f.el, meters(focusScope, hub, 'strip', s.index, 2)), f.valueEl),
        h('div', { class: 'sb-focus-detail' },
          h('h2', { class: 'sb-insp-title' }, stripName(store, s)),
          h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')),
            deviceSelect(focusScope, store, k('in.device'), ctx.devices, 'in')),
          h('div', { class: 'sb-label' }, t('ui.console.bus_assignment')),
          routeButtons(focusScope, store, s, buses),
          h('div', { class: 'sb-label' }, t('ui.console.matrix_level')),
          buses.map((b) => bind(focusScope, levelBar(store, `${k('layer')}[${b.index}]`, { label: busName(store, b) }))),
          h('div', { class: 'sb-label' }, t('ui.console.modules')),
          dspPanel(focusScope, store, s, ctx),
          h('div', { class: 'sb-row-3' },
            bind(focusScope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
            bind(focusScope, toggle(store, k('solo'), 'S', { cls: 'sb-s', title: t('ui.console.solo') })),
            bind(focusScope, toggle(store, k('mono'), 'Mo', { title: t('ui.console.mono') }))))));
  };

  strips.forEach((s, i) => {
    const tab = h('button', { type: 'button', role: 'tab', class: 'sb-focus-tab', 'aria-selected': 'false',
      onclick: () => { selected = i; renderFocus(); } },
      h('span', { class: 'sb-ellipsis' }, stripName(store, s)), meters(scope, hub, 'strip', s.index, 2));
    tabs.append(tab);
  });
  const side = h('aside', { class: 'sb-focus-buses sb-scroll', 'aria-label': t('ui.console.outputs_a') },
    buses.map((b) => h('div', { class: 'sb-focus-bus' },
      h('div', { class: 'sb-row-3' }, h('span', { class: 'sb-mono sb-strip-name' }, busName(store, b)),
        bind(scope, toggle(store, `bus[${b.index}].mute`, 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
        meters(scope, hub, 'bus', b.index, 2)),
      bind(scope, levelBar(store, `bus[${b.index}].gain`, { label: t('ui.console.fader') })))));
  renderFocus();
  return h('div', { class: 'sb-console sb-design-c' }, tabs, h('div', { class: 'sb-focus-body' }, focus, side));
}

function recorderBar(scope, ctx) {
  const { conn, store, hub, buses } = ctx;
  const time = h('span', { class: 'sb-mono sb-rec-time' }, '0:00');
  const state = h('span', { class: 'sb-hint' }, t('ui.recorder.ready'));
  const rec = h('button', { type: 'button', class: 'sb-btn sb-rec', 'aria-pressed': 'false' }, '● ' + t('ui.recorder.record'));
  const stop = h('button', { type: 'button', class: 'sb-btn' }, '■ ' + t('ui.recorder.stop'));
  const src = h('select', { class: 'sb-sel sb-rec-src', 'aria-label': paramLabel('recorder.bus') },
    buses.map((b) => h('option', { value: b.index }, busName(store, b))));
  src.addEventListener('change', () => store.set('recorder.bus', Number(src.value)));
  scope.add(store.watch('recorder.bus', (v) => { src.value = String(v); }));
  const fmt = (s) => `${Math.floor(s / 3600) ? Math.floor(s / 3600) + ':' : ''}${String(Math.floor(s / 60) % 60).padStart(Math.floor(s / 3600) ? 2 : 1, '0')}:${String(Math.floor(s % 60)).padStart(2, '0')}`;
  scope.add(hub.onData((d) => {
    const r = d.recorder || {};
    rec.setAttribute('aria-pressed', r.recording ? 'true' : 'false');
    time.textContent = fmt(r.seconds || 0);
    state.textContent = r.recording ? t('ui.recorder.recording') : t('ui.recorder.ready');
  }));
  rec.addEventListener('click', () => conn.request('recorder', { action: 'start' }));
  stop.addEventListener('click', async () => {
    const r = await conn.request('recorder', { action: 'stop' });
    if (r.file) state.textContent = r.file;
  });
  const details = h('label', { class: 'sb-details-toggle' }, h('input', { type: 'checkbox', checked: ctx.details }), t('ui.console.details'));
  details.querySelector('input').addEventListener('change', (e) => {
    try { localStorage.setItem('sb-details', e.target.checked ? '1' : '0'); } catch { /* storage unavailable */ }
    window.dispatchEvent(new Event('sb-rerender'));
  });
  // Replay Buffer app: keeps the last seconds of a bus; the button writes them to a file.
  let replayBtn = null;
  if (hasApp(ctx, 'sb.replay')) {
    conn.request('replay', { action: 'start' });
    replayBtn = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
      const r = await conn.request('replay', { action: 'save' });
      state.textContent = r.ok ? r.file : (r.error || '');
    } }, `${t('app.sb.replay')}: ${t('ui.action.save')}`);
  }
  return h('div', { class: 'sb-toolbar', role: 'toolbar', 'aria-label': t('ui.recorder.title') },
    h('span', { class: 'sb-label' }, t('ui.recorder.title')), rec, stop, time, src, replayBtn, state, details);
}

// Simple view: only what is in use – channels with a device, the first buses, no processing bars.
// The "Details" switch shows everything.
export function simplify(ctx) {
  const { store } = ctx;
  const live = (ctx.status.driver?.endpoints ?? 0) > 0 || (ctx.status.driver?.vb_cable ?? 0) > 0;
  const used = ctx.strips.filter((s) => !s.virtual && store.get(`strip[${s.index}].in.device`, ''));
  const strips = ctx.strips.filter((s) => (s.virtual ? live : used.length === 0 || used.includes(s)));
  const hardware = ctx.buses.filter((b) => b.type !== 'virtual');
  const virtual = ctx.buses.filter((b) => b.type === 'virtual');
  const buses = [...hardware.filter((b, i) => i === 0 || store.get(`bus[${b.index}].out.device`, '')), ...virtual.slice(0, 1)];
  return { strips, buses };
}

// Scenes (Scenes app): saved mixer states, recalled with a crossfade.
function scenesBar(scope, ctx) {
  const { conn, store } = ctx;
  const sel = h('select', { class: 'sb-sel', 'aria-label': t('app.sb.scenes') });
  const name = h('input', { class: 'sb-in', placeholder: t('ui.profiles.name'), 'aria-label': t('ui.profiles.name'), maxlength: 80 });
  const state = h('span', { class: 'sb-hint', role: 'status' });
  const refresh = async (select) => {
    const r = await conn.request('profiles', { action: 'list' });
    const names = (r.profiles || []).map((p) => p.name).sort((a, b) => a.localeCompare(b));
    sel.replaceChildren(...names.map((n) => h('option', { value: n }, n)));
    if (select) sel.value = select;
  };
  store.load(['scene']);
  const recall = async (n) => {
    const r = await conn.request('profiles', { action: 'load', name: n, fade_ms: Number(store.get('scene.fade_ms', 500)) });
    state.textContent = r.ok ? '' : (r.error || '');
  };
  sel.addEventListener('change', () => recall(sel.value));
  const save = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    const n = name.value.trim();
    if (!n) { name.focus(); return; }
    const r = await conn.request('profiles', { action: 'save', name: n });
    if (r.ok) { name.value = ''; refresh(r.name); } else state.textContent = r.error || '';
  } }, t('ui.action.save'));
  refresh();
  return h('div', { class: 'sb-toolbar', role: 'toolbar', 'aria-label': t('app.sb.scenes') },
    h('span', { class: 'sb-label' }, t('app.sb.scenes')), sel, name, save, state);
}

export function renderConsole(scope, ctx) {
  let details = false;
  try { details = localStorage.getItem('sb-details') === '1'; } catch { /* storage unavailable */ }
  if (!details) ctx = { ...ctx, ...simplify(ctx) };
  ctx = { ...ctx, details };
  const design = ctx.store.get('ui.console_design', 'strips');
  const scenes = hasApp(ctx, 'sb.scenes') ? scenesBar(scope, ctx) : null;
  const body = design === 'matrix' ? designB(scope, ctx) : design === 'focus' ? designC(scope, ctx) : designA(scope, ctx);
  return h('div', { class: 'sb-console-wrap' }, recorderBar(scope, ctx), scenes, body);
}

export { tp };
