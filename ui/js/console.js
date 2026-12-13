// The console as a patchbay (design F2a-3): inputs in rows on the left, outputs on the right, a cable for every route
// between them (drag from the dot of a row to the dot of an output); the level of an input runs through its cables.
// A click on a track opens its settings on the right.

import { paramRows } from './forms.js';
import { h, Scope } from './dom.js';
import { t, tp, enumLabel, paramLabel } from './i18n.js';
import { levelBar, toggle, hfader, hmeter, fmtDb } from './controls.js';
import { cableLayer } from './patchbay.js';
import { onMedia, mediaForDevice, mediaPosition } from './nowplaying.js';
import { deviceLabel } from './devicelabels.js';
import { hasApp } from './features.js';
import { reveal } from './motion.js';
import { trackAppIcon } from './app-icon.js';
import { cassette } from './cassette.js';

const RAIL = ['#e0875f', '#7fa7e8', '#5cc08a', '#e0b050', '#c77fa8', '#4fb8c4', '#9a86d8'];  // channel colors of the Pro design

export function layoutInfo(store, counts) {
  const strips = [], buses = [];
  let hw = 0, vin = 0, a = 0, b = 0;
  for (let s = 0; s < counts.strips; s++) {
    const type = store.get(`strip[${s}].type`, 'hardware');
    const virtual = type === 'virtual';
    const n = virtual ? ++vin : ++hw;
    strips.push({ index: s, type, virtual, number: n, removed: !!store.get(`strip[${s}].removed`, false) });
  }
  for (let i = 0; i < counts.buses; i++) {
    const type = store.get(`bus[${i}].type`, 'hardware');
    const short = type === 'virtual' ? 'B' + ++b : 'A' + ++a;
    buses.push({ index: i, type, short, removed: i > 0 && !!store.get(`bus[${i}].removed`, false) });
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

// Device picker with a search field (a PC has dozens of devices and programs): a button that shows the choice and
// opens a list with a filter box; running programs come first, then everything installed.
export function deviceSelect(scope, ctx, key, dir, { allowDefault = false } = {}) {
  const { store, devices } = ctx;
  const wrap = h('div', { class: 'sb-combo' });
  const button = h('button', { type: 'button', class: 'sb-sel sb-combo-btn', 'data-focus': key, 'data-setting': key,
    'aria-haspopup': 'listbox', 'aria-expanded': 'false', 'aria-label': t('ui.console.device') });
  wrap.append(button);
  const entries = () => {
    const list = devices.filter((x) => x.dir === dir);
    const programs = list.filter((d) => d.kind === 'program');
    const audio = list.filter((d) => d.kind !== 'program');
    const ordered = [...programs.filter((d) => d.bus === 'running'), ...programs.filter((d) => d.bus !== 'running')];
    const rows = (items, group) => items.map((d) => ({
      id: d.id, label: deviceLabel(d) + (d.default ? ' *' : ''), group,
    }));
    return [
      { id: '', label: allowDefault ? t('ui.console.default_device') : t('ui.console.no_device'), group: '' },
      ...rows(audio.filter((d) => d.api !== 'asio' && !d.virtual), t('ui.console.group_devices')),
      ...rows(audio.filter((d) => d.api !== 'asio' && d.virtual), t(dir === 'in' ? 'ui.console.virtual_inputs' : 'ui.console.virtual_outputs_b')),
      ...rows(audio.filter((d) => d.api === 'asio'), 'ASIO'),
      ...rows(ordered, t('ui.console.group_programs')),
    ];
  };
  const showCurrent = () => {
    const id = store.get(key, '') || '';
    const device = id && devices.find((d) => d.id === id && d.dir === dir);
    if (!id) button.textContent = t(allowDefault ? 'ui.console.default_device' : 'ui.console.no_device');
    else button.textContent = device ? deviceLabel(device) + (device.kind !== 'program' && device.default ? ' *' : '') :
      `${ctx.deviceNames?.get(`${dir}:${id}`) || id} · ${t('ui.console.device_unavailable')}`;
  };
  showCurrent();
  scope.add(store.watch(key, showCurrent));
  let redrawList = null;
  scope.add(ctx.onDevices(() => { showCurrent(); redrawList?.(); }));

  let pop = null;
  const close = () => {
    if (!pop) return;
    pop.remove();
    pop = null;
    redrawList = null;
    button.setAttribute('aria-expanded', 'false');
    document.removeEventListener('pointerdown', outside, true);
  };
  const outside = (e) => { if (pop && !pop.contains(e.target) && e.target !== button) close(); };
  scope.add(close);
  button.addEventListener('click', () => {
    if (pop) { close(); return; }
    const search = h('input', { type: 'search', class: 'sb-search', placeholder: t('ui.action.search'), 'aria-label': t('ui.action.search'), autocomplete: 'off' });
    const list = h('div', { class: 'sb-combo-list', role: 'listbox' });
    let active = 0;
    let shown = [];
    const draw = () => {
      const q = search.value.trim().toLowerCase();
      shown = entries().filter((e) => !q || (e.label + ' ' + e.id).toLowerCase().includes(q));
      active = Math.min(active, Math.max(0, shown.length - 1));
      let group = null;
      list.replaceChildren(...shown.flatMap((e, i) => {
        const out = [];
        if (e.group !== group) { group = e.group; if (group) out.push(h('div', { class: 'sb-combo-group' }, group)); }
        out.push(h('div', { class: 'sb-combo-item' + (i === active ? ' on' : '') + (e.id === (store.get(key, '') || '') ? ' cur' : ''), role: 'option', 'data-i': String(i),
          onclick: () => { store.set(key, e.id); close(); button.focus(); } }, e.label));
        return out;
      }));
      if (shown.length === 0) list.append(h('div', { class: 'sb-hint sb-combo-group' }, t('ui.apps.none')));
      list.querySelector('.on')?.scrollIntoView({ block: 'nearest' });
    };
    redrawList = draw;
    search.addEventListener('input', () => { active = 0; draw(); });
    search.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowDown') { active = Math.min(shown.length - 1, active + 1); draw(); e.preventDefault(); }
      else if (e.key === 'ArrowUp') { active = Math.max(0, active - 1); draw(); e.preventDefault(); }
      else if (e.key === 'Enter' && shown[active]) { store.set(key, shown[active].id); close(); button.focus(); }
      else if (e.key === 'Escape') { close(); button.focus(); }
    });
    pop = h('div', { class: 'sb-combo-pop' }, search, list);
    const r = button.getBoundingClientRect();
    const below = window.innerHeight - r.bottom;
    const width = Math.min(Math.max(r.width, 320), window.innerWidth - 16);
    const opensBelow = below > 260 || below > r.top;
    pop.style.left = `${Math.max(8, Math.min(r.left, window.innerWidth - width - 8))}px`;
    pop.style.width = `${width}px`;
    pop.style.maxHeight = `min(420px, ${Math.max(0, (opensBelow ? below : r.top) - 12)}px)`;
    if (opensBelow) pop.style.top = `${r.bottom + 4}px`;
    else pop.style.bottom = `${window.innerHeight - r.top + 4}px`;
    document.body.append(pop);
    button.setAttribute('aria-expanded', 'true');
    document.addEventListener('pointerdown', outside, true);
    draw();
    search.focus();
    reveal(pop, pop.style.bottom ? 3 : -3);
  });
  return wrap;
}

// ─── The console: tracks from left to right, click one to set it up ─────────

const initialOf = (text) => text.replace(/\(.*$/, '').trim().slice(0, 1).toUpperCase();
const trackTime = (seconds) => {
  const n = Math.floor(seconds);
  return `${Math.floor(n / 60)}:${String(n % 60).padStart(2, '0')}`;
};

function sourceIcon(kind) {
  const d = kind === 'strip' ? 'M9 10V6a3 3 0 0 1 6 0v4a3 3 0 0 1-6 0zm-3-1v1a6 6 0 0 0 12 0V9m-6 7v5m-3 0h6' : 'M4 9h4l5-4v14l-5-4H4zm12-1a6 6 0 0 1 0 8m2-10a9 9 0 0 1 0 12';
  return h('svg', { viewBox: '0 0 24 24', width: 23, height: 23, 'aria-hidden': 'true' },
    h('path', { d, fill: 'none', stroke: 'currentColor', 'stroke-width': 1.5, 'stroke-linecap': 'round', 'stroke-linejoin': 'round' }));
}

function isDjTrack(store, kind, item) {
  return kind === 'strip' && store.get(`strip[${item.index}].in.source`) === 'soundbar:dj';
}

// What a track shows on its left: when the program that feeds it is playing something, its cover, title and artist
// (with a progress line); otherwise the program or device it is fed from.
function mediaBlock(ctx, kind, item) {
  const { store } = ctx;
  const art = h('div', { class: 'sb-track-art', 'aria-hidden': 'true' });
  const appIcon = trackAppIcon(ctx.conn);
  const line1 = h('div', { class: 'sb-media-title sb-ellipsis', id: `media-${kind}-${item.index}` });
  const line2 = h('div', { class: 'sb-media-sub sb-ellipsis' });
  const fill = h('i');
  const time = h('span', { class: 'sb-media-time sb-mono', 'aria-hidden': 'true' });
  const progress = h('div', { class: 'sb-media-bar', role: 'progressbar', 'aria-labelledby': line1.id, 'aria-valuemin': 0 }, fill);
  const timeline = h('div', { class: 'sb-media-timeline' }, progress, time);
  const el = h('div', { class: 'sb-media' }, art, h('div', { class: 'sb-media-text' }, line1, line2, timeline));
  const djTrack = isDjTrack(store, kind, item);
  let media = [], dj = null, matched = null, artwork = '';
  const deviceKey = kind === 'strip' ? `strip[${item.index}].in.device` : `bus[${item.index}].out.device`;
  const tick = () => {
    if (!matched || !(matched.duration > 0)) return;
    const position = djTrack ? matched.position : mediaPosition(matched);
    const elapsed = trackTime(position);
    const total = trackTime(matched.duration);
    fill.style.setProperty('--p', String(position / matched.duration));
    progress.setAttribute('aria-valuenow', String(Math.floor(position)));
    progress.setAttribute('aria-valuemax', String(Math.floor(matched.duration)));
    time.textContent = `${elapsed} / ${total}`;
  };
  const redraw = () => {
    const d = String(store.get(deviceKey, '') || '');
    const info = ctx.devices.find((x) => x.id === d);
    const dir = kind === 'strip' ? 'in' : 'out';
    const label = d ? (info?.name || ctx.deviceNames?.get(`${dir}:${d}`) || d.replace(/^app:/, '')) : '';
    const deck = dj?.decks.find((entry) => entry.playing) || dj?.decks.find((entry) => entry.title);
    const playingDecks = dj?.decks.filter((entry) => entry.playing) || [];
    matched = djTrack ? (deck && {
      title: (playingDecks.length ? playingDecks : [deck]).map((entry) => entry.title).join(' / '),
      artist: t('app.sb.dj'), duration: deck.duration, position: deck.seconds, playing: playingDecks.length > 0,
    }) : mediaForDevice(d, media);
    appIcon.update(d, info, matched?.app);
    const fallback = djTrack ? 'DJ' : d.startsWith('app:') && label ? initialOf(label) : '';
    const cover = matched?.cover;
    const identity = cover || `source:${fallback}`;
    if (artwork !== identity) {
      artwork = identity;
      const source = fallback ? h('span', null, fallback) : sourceIcon(kind);
      art.replaceChildren(source);
      if (cover) {
        const image = h('img', { alt: '', draggable: 'false', onload: () => {
          if (artwork !== identity || !art.isConnected) return;
          art.append(image);
          reveal(image, 0);
        } });
        image.src = cover;
      }
    }
    el.classList.toggle('has-media', !!matched);
    el.classList.toggle('playing', !!matched?.playing);
    const title = matched?.title || (djTrack ? t('ui.dj.empty') : label || t('ui.console.no_device'));
    const subtitle = matched ? (matched.artist || label) : d && !info ? t('ui.console.device_unavailable') : '';
    if (line1.textContent !== title) line1.title = line1.textContent = title;
    if (line2.textContent !== subtitle) line2.title = line2.textContent = subtitle;
    line2.hidden = !line2.textContent;
    timeline.hidden = !(matched?.duration > 0);
    tick();
  };
  redraw();
  return { el, appIcon: appIcon.el, redraw, deviceKey, tick,
    setMedia: (m) => { media = m; redraw(); },
    setDj: (status) => {
      dj = status?.strip === item.index && Array.isArray(status.decks) ? status : null;
      redraw();
    } };
}

function trackRow(scope, ctx, kind, item, select) {
  const { store, hub } = ctx;
  const isStrip = kind === 'strip';
  const k = (p) => `${kind}[${item.index}].${p}`;
  const name = isStrip ? stripName(store, item) : busName(store, item);
  const media = mediaBlock(ctx, kind, item);
  scope.add(store.watch(media.deviceKey, media.redraw));
  scope.add(ctx.onDevices(media.redraw));
  if (isDjTrack(store, kind, item)) scope.add(hub.onData((data) => media.setDj(data.dj)));
  else scope.add(onMedia(media.setMedia));
  const timer = setInterval(media.tick, 500);
  scope.add(() => clearInterval(timer));
  const f = hfader(store, k('gain'), { label: `${name} · ${t('ui.console.fader')}` });
  scope.add(f.dispose);
  const channels = isStrip ? ctx.stripChannels(item.index) : 2;
  const meterBox = h('div', { class: 'sb-hmeters' });
  for (let c = 0; c < Math.min(2, channels); c++) {
    const m = hmeter();
    meterBox.append(m.el);
    scope.add(hub.add(kind, item.index, c, m));
  }
  const lufs = !isStrip && hasApp(ctx, 'sb.loudness') ? h('span', { class: 'sb-mono sb-lufs', title: 'LUFS' }, '') : null;
  if (lufs) scope.add(hub.onData((d) => { const v = d.lufs?.buses?.[item.index]; lufs.textContent = v > -100 ? `${v.toFixed(1)} LUFS` : ''; }));
  const row = h('section', { class: 'sb-track ' + (isStrip ? 'is-in' : 'is-out'), 'aria-label': name, tabindex: 0, role: 'group' },
    media.el,
    h('div', { class: 'sb-track-main' },
      h('div', { class: 'sb-track-head' }, h('span', { class: 'sb-track-name sb-ellipsis' }, name), lufs, f.valueEl),
      h('div', { class: 'sb-track-level' }, h('div', { class: 'sb-track-bar' }, meterBox, f.el), media.appIcon)),
    h('div', { class: 'sb-track-btns' },
      bind(scope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') })),
      isStrip ? bind(scope, toggle(store, k('solo'), 'S', { cls: 'sb-s', title: t('ui.console.solo') })) : null),
    h('button', { type: 'button', class: 'sb-jack', 'data-kind': kind, 'data-index': String(item.index), 'data-focus': `jack-${kind}-${item.index}`,
      'aria-label': `${t('ui.console.bus_assignment')} · ${name}`, title: `${t('ui.console.bus_assignment')} · ${name}` }));
  row.style.setProperty('--rail', isStrip ? RAIL[item.index % RAIL.length] : 'var(--accent)');
  row.addEventListener('pointerdown', () => select(kind, item.index), true);
  row.addEventListener('keydown', (e) => { if ((e.key === 'Enter' || e.key === ' ') && e.target === row) { select(kind, item.index); e.preventDefault(); } });
  return row;
}

function asioPatch(scope, ctx, deviceKey, patterns) {
  const patch = h('div', { class: 'sb-asio-patch', hidden: true });
  const bindings = new Scope();
  scope.add(() => bindings.dispose());
  const draw = (id) => {
    bindings.dispose();
    patch.hidden = !id?.startsWith('asio:');
    patch.replaceChildren(...(patch.hidden ? [] : [paramRows(bindings, ctx, patterns, { arrays: true })]));
  };
  scope.add(ctx.store.watch(deviceKey, draw));
  return patch;
}

// Everything about one input channel: device, where it goes, level and modules.
function stripInspector(scope, ctx, s) {
  const { store, buses } = ctx;
  const k = (p) => `strip[${s.index}].${p}`;
  const insert = ctx.status.asio?.insert_routes?.find((route) => route.strip === s.index);
  const djTrack = isDjTrack(store, 'strip', s);
  return [
    h('h2', { class: 'sb-insp-title' }, stripName(store, s)),
    djTrack ? h('a', { class: 'sb-text-link', href: '#dj' }, t('ui.dj.open')) :
      h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')),
        deviceSelect(scope, ctx, k('in.device'), 'in')),
    !djTrack ? asioPatch(scope, ctx, k('in.device'), [k('in.asio_ch[*]')]) : null,
    ctx.status.asio?.available ? paramRows(scope, ctx, [k('asio_insert'), k('asio_insert_tap')]) : null,
    insert ? h('output', { class: 'sb-hint' }, `SoundBar Insert ASIO · ${insert.first}–${insert.first + insert.channels - 1}`) : null,
    bind(scope, toggle(store, `recorder.arm[${s.index}]`, t('ui.settings.recorder_arm'))),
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
  return [
    h('h2', { class: 'sb-insp-title' }, busName(store, b)),
    h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, t('ui.console.device')),
      deviceSelect(scope, ctx, k('out.device'), 'out', { allowDefault: b.index === 0 || b.type === 'virtual' })),
    bind(scope, levelBar(store, k('gain'), { label: t('ui.console.fader') })),
    h('label', { class: 'sb-field' }, h('span', { class: 'sb-label' }, paramLabel(k('mono'))), mono),
    h('div', { class: 'sb-row-3' }, bind(scope, toggle(store, k('mute'), 'M', { cls: 'sb-m', title: t('ui.console.mute') }))),
    paramRows(scope, ctx, [k('mode'), k('limit'), k('delay')]),
    asioPatch(scope, ctx, k('out.device'), [b.index === 0 ? 'engine.asio.a1_first_out' : k('out.asio_first')]),
  ];
}

export function orderedTracks(order, keys) {
  const valid = new Set(keys);
  const known = [...new Set(String(order || '').split(','))].filter((key) => valid.delete(key));
  return [...known, ...valid];
}

export function moveTrack(order, from, to, after) {
  if (from === to || !order.includes(from) || !order.includes(to)) return order;
  const next = order.filter((key) => key !== from);
  next.splice(next.indexOf(to) + Number(after), 0, from);
  return next;
}

function trackPicker(scope, ctx, setBusy) {
  const { conn } = ctx;
  const title = t('ui.console.add_track');
  const dialog = h('dialog', { class: 'sb-track-dialog', role: 'dialog', 'aria-modal': 'true', 'aria-label': title });
  const button = h('button', { type: 'button', class: 'sb-btn sb-track-add', 'aria-label': title, 'data-focus': 'add-track' }, '＋ ', title);
  const nativeModal = typeof dialog.showModal === 'function';
  const backdrop = nativeModal ? null : h('div', { class: 'sb-track-backdrop', hidden: true, 'aria-hidden': 'true' });
  const close = () => {
    if (nativeModal) dialog.close();
    else {
      dialog.removeAttribute('open');
      backdrop.hidden = true;
      button.focus();
    }
  };
  const kinds = [
    ['input', 'ui.console.hardware_inputs'], ['app', 'ui.console.group_programs'],
    ['virtual_input', 'ui.console.virtual_inputs'], ['output', 'ui.console.outputs_a'], ['virtual_output', 'ui.console.virtual_outputs_b'],
  ];
  const kind = h('select', { class: 'sb-sel', 'aria-label': title }, kinds.map(([id, label]) => h('option', { value: id }, t(label))));
  const search = h('input', { type: 'search', class: 'sb-search', placeholder: t('ui.action.search'), 'aria-label': t('ui.action.search') });
  const endpoints = h('select', { class: 'sb-sel', size: 6, 'aria-label': t('ui.console.device') });
  const state = h('span', { class: 'sb-hint', role: 'status' });
  const add = h('button', { type: 'submit', class: 'sb-btn sb-primary' }, title);
  const cancel = h('button', { type: 'button', class: 'sb-btn', onclick: close }, t('ui.action.cancel'));
  const form = h('form', null, h('h2', null, title), kind, search, endpoints, state, h('div', { class: 'sb-track-dialog-actions' }, cancel, add));
  dialog.append(form);
  const filter = () => {
    const current = endpoints.value;
    const type = kind.value;
    const output = type.endsWith('output');
    const app = type === 'app';
    const virtual = type.startsWith('virtual');
    const query = search.value.toLocaleLowerCase().trim();
    const available = ctx.devices.filter((d) => d.dir === (output ? 'out' : 'in') && (d.kind === 'program') === app &&
      (app || Boolean(d.virtual) === virtual) && deviceLabel(d).toLocaleLowerCase().includes(query));
    endpoints.replaceChildren(...available.map((d) => h('option', { value: d.id }, deviceLabel(d))));
    if (!app && !query) endpoints.append(h('option', { value: '' }, t('ui.console.no_device')));
    const restored = Array.from(endpoints.options).findIndex((option) => option.value === current);
    endpoints.selectedIndex = current && restored >= 0 ? restored : endpoints.options.length ? 0 : -1;
    add.disabled = endpoints.selectedIndex < 0;
  };
  scope.add(ctx.onDevices(filter));
  kind.addEventListener('change', filter);
  search.addEventListener('input', filter);
  if (!nativeModal) {
    dialog.classList.add('sb-track-dialog-fallback');
    backdrop.addEventListener('click', close);
    dialog.addEventListener('keydown', (event) => {
      if (event.key === 'Escape') { event.preventDefault(); close(); }
      if (event.key !== 'Tab') return;
      const last = add.disabled ? cancel : add;
      if (event.shiftKey && document.activeElement === kind) { event.preventDefault(); last.focus(); }
      if (!event.shiftKey && document.activeElement === last) { event.preventDefault(); kind.focus(); }
    });
  }
  button.addEventListener('click', () => {
    filter();
    if (nativeModal) dialog.showModal();
    else { backdrop.hidden = false; dialog.setAttribute('open', ''); }
    search.focus();
  });
  form.addEventListener('submit', async (event) => {
    event.preventDefault();
    add.disabled = true;
    setBusy(true);
    try {
      const reply = await conn.request('track_add', { kind: kind.value, device: endpoints.value });
      if (!dialog.isConnected) return;
      if (!reply.ok) { state.textContent = reply.error; filter(); return; }
      ctx.console.selected = { kind: reply.kind, index: reply.index };
      close();
      await ctx.refreshLayout();
    } finally { setBusy(false); }
  });
  return { button, backdrop, dialog };
}

function signalPath(scope, ctx, kind, item) {
  const { store, hub, conn } = ctx;
  const isInput = kind === 'strip';
  const key = `${kind}[${item.index}]`;
  const route = h('div', { class: 'sb-signal-steps' });
  const state = h('div', { class: 'sb-hint', role: 'status' });
  let rows = [], lastUpdate = 0, levels = {};
  const endpoint = (dir, index) => {
    const paths = ctx.status.audio_paths || {};
    const device = (dir === 'in' ? paths.inputs : paths.outputs)?.find((d) => d.index === index && d.active && d.api !== 'null');
    return device || (paths[dir === 'in' ? 'asio_input' : 'asio_output'] === index
      ? { name: 'SoundBar Virtual ASIO', api: 'asio', sample_rate: ctx.status.sample_rate } : null);
  };
  const maxLevel = (values) => values?.length ? Math.max(...values) : undefined;
  const deviceLabel = (dir, id, actual) => actual?.name || ctx.deviceNames.get(dir + ':' + id) || t('ui.console.no_device');
  const facts = (device) => device ? [
    device.api?.toUpperCase(), device.sample_rate && `${device.sample_rate} Hz`, device.channels && `${device.channels} ch`,
  ].filter(Boolean).join(' · ') : '';
  const test = (dir, id) => id ? h('a', { href: '#settings', class: 'sb-text-link', onclick: () => {
    try {
      sessionStorage.setItem('sb-settings-target', 'device.check');
      sessionStorage.setItem('sb-device-check-target', dir + '|' + id);
    } catch { /* storage unavailable */ }
  } }, t('ui.checker.title')) : null;
  const stage = ({ name, detail, note, read, action }) => {
    const reading = h('span', { class: 'sb-mono sb-signal-db' });
    const bar = h('span', { class: 'sb-signal-meter', 'aria-hidden': 'true' }, h('i'));
    const status = h('span', { class: 'sb-hint sb-signal-note' });
    const el = h('div', { class: 'sb-signal-stage' },
      h('div', { class: 'sb-signal-name' }, name, detail ? h('small', { class: 'sb-hint' }, detail) : null),
      reading, bar, status, action);
    rows.push({ reading, bar, status, note, read });
    return el;
  };
  const busStage = (bus) => {
    const device = endpoint('out', bus.index);
    const assigned = store.get(`bus[${bus.index}].out.device`, '');
    const fallback = assigned && device?.id && device.id !== assigned;
    const muted = store.get(`bus[${bus.index}].mute`);
    const note = muted ? 'ui.console.mute' : fallback ? 'ui.console.default_device' :
      !device ? (assigned ? 'ui.console.device_unavailable' : 'ui.console.no_output') : '';
    return stage({
      name: busName(store, bus),
      detail: [deviceLabel('out', assigned, device), facts(device), isInput &&
        t(store.get(key + `.layer_post[${bus.index}]`, true) ? 'ui.signal.post_fader' : 'ui.signal.pre_fader')].filter(Boolean).join(' · '),
      note, action: test('out', device?.id || assigned), read: (m) => maxLevel(m.buses?.[bus.index]),
    });
  };
  const drawLevels = () => {
    for (const { reading, bar, status, note, read } of rows) {
      const db = read(levels);
      const signal = Number.isFinite(db) && db > -90;
      reading.textContent = db === undefined ? '—' : `${fmtDb(db)} dB`;
      bar.style.setProperty('--level', `${Math.max(0, Math.min(100, (Number(db) + 60) * 100 / 60)) || 0}%`);
      const label = note || (db !== undefined && !signal ? 'ui.console.no_signal' : '');
      status.textContent = label ? t(label) : '';
      status.hidden = !label;
    }
  };
  const draw = () => {
    rows = [];
    if (conn.state !== 'open') {
      state.textContent = t('ui.status.disconnected');
      route.replaceChildren();
      return;
    }
    const stages = [];
    if (isInput) {
      const id = store.get(key + '.in.device', '');
      const device = endpoint('in', item.index);
      const peers = ctx.allBuses.filter((bus) => !bus.removed && store.get(key + `.route[${bus.index}]`));
      const muted = store.get(key + '.mute');
      const soloedOut = !store.get(key + '.solo') &&
        ctx.allStrips.some((strip) => !strip.removed && store.get(`strip[${strip.index}].solo`));
      stages.push(stage({ name: t('ui.signal.input'), detail: [deviceLabel('in', id, device), facts(device)].filter(Boolean).join(' · '),
        note: id && !device ? 'ui.console.device_unavailable' : '', action: test('in', device?.id || id), read: (m) => m.input_peaks?.[item.index] }),
      stage({ name: t('ui.signal.pre_fader'), detail: stripName(store, item), read: (m) => m.pre_fader_peaks?.[item.index] }),
      stage({ name: t('ui.signal.post_fader'), note: muted ? 'ui.console.mute' : soloedOut ? 'ui.signal.other_solo' : '',
        read: (m) => maxLevel(m.strips?.[item.index]) }),
      ...peers.map(busStage));
      state.textContent = peers.length ? '' : t('ui.console.no_route');
    } else {
      const peers = ctx.allStrips.filter((strip) => !strip.removed && store.get(`strip[${strip.index}].route[${item.index}]`));
      stages.push(...peers.map((strip) => {
        const post = store.get(`strip[${strip.index}].layer_post[${item.index}]`, true);
        return stage({ name: stripName(store, strip), detail: t(post ? 'ui.signal.post_fader' : 'ui.signal.pre_fader'),
          read: (m) => post ? maxLevel(m.strips?.[strip.index]) : m.pre_fader_peaks?.[strip.index] });
      }), busStage(item));
      state.textContent = peers.length ? '' : t('ui.console.no_route');
    }
    route.replaceChildren(...stages);
    drawLevels();
  };
  scope.add(ctx.onDevices(draw));
  scope.add(store.watchAll((_, name) => {
    if (/^(strip|bus)\[\d+\]\.(route|layer_post|mute|solo|label|in\.device|out\.device)/.test(name)) draw();
  }));
  scope.add(hub.onData((data) => {
    levels = data;
    const now = performance.now();
    if (now - lastUpdate >= 115) { lastUpdate = now; drawLevels(); }
  }));
  scope.add(conn.onState(draw));
  return h('section', { class: 'sb-signal-path' }, h('h3', { class: 'sb-label' }, t('ui.console.signal_path')), route, state);
}

function trackActions(ctx, kind, item, select, edit, localName) {
  const name = `${kind}[${item.index}].label`;
  const djTrack = isDjTrack(ctx.store, kind, item);
  const menu = h('details', { class: 'sb-track-menu' });
  const summary = h('summary', { 'aria-label': t('ui.console.track_actions'), title: t('ui.console.track_actions'),
    'data-focus': `actions-${kind}:${item.index}` }, '⋯');
  const field = h('input', { class: 'sb-in', type: 'text', 'aria-label': t('ui.action.rename'), maxlength: 80 });
  const form = h('form', { class: 'sb-track-rename', hidden: true }, field,
    h('button', { type: 'submit', class: 'sb-btn' }, t('ui.action.save')));
  const action = (label, onclick, disabled = false) => h('button', { type: 'button', class: 'sb-btn', onclick, disabled }, label);
  const close = () => { menu.open = false; form.hidden = true; };
  const selectDevice = () => {
    close();
    select(kind, item.index);
    const device = kind === 'strip' ? 'in' : 'out';
    const picker = document.querySelector(`.sb-inspector [data-focus="${kind}[${item.index}].${device}.device"]`);
    picker?.scrollIntoView({ block: 'nearest' });
    picker?.focus({ preventScroll: true });
    picker?.click();
  };
  const panel = h('div', { class: 'sb-track-menu-actions' },
    action(t('ui.action.rename'), () => {
      field.value = ctx.store.get(name, '');
      field.placeholder = localName;
      form.hidden = false;
      field.focus();
      field.select();
    }), form,
    djTrack ? null : action(t('ui.console.change_device'), selectDevice),
    djTrack ? null : action(t('ui.action.duplicate'), () => { close(); edit('duplicate', kind, item.index); }),
    action(t('ui.action.remove'), () => { close(); edit('remove', kind, item.index); }, kind === 'bus' && item.index === 0));
  form.addEventListener('submit', (event) => {
    event.preventDefault();
    close();
    edit('rename', kind, item.index, field.value.trim());
  });
  menu.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && menu.open) { close(); summary.focus(); event.stopPropagation(); }
  });
  menu.append(summary, panel);
  return menu;
}

function designTracks(scope, ctx) {
  const { strips, buses, store } = ctx;
  const items = (kind) => kind === 'strip' ? strips : buses;
  const saved = ctx.console.selected;
  let sel = saved && items(saved.kind).some((item) => item.index === saved.index) ? saved :
    strips.length ? { kind: 'strip', index: strips[0].index } : buses.length ? { kind: 'bus', index: buses[0].index } : null;
  const inspector = h('aside', { class: 'sb-inspector sb-scroll', 'aria-label': t('ui.console.inspector') });
  const inspScope = new Scope();
  scope.add(() => inspScope.dispose());
  const rows = new Map();
  const drawInspector = (animate) => {
    inspScope.dispose();
    if (!sel) return;
    const item = items(sel.kind).find((x) => x.index === sel.index);
    const fields = sel.kind === 'strip' ? stripInspector(inspScope, ctx, item) : busInspector(inspScope, ctx, item);
    fields.splice(1, 0, signalPath(inspScope, ctx, sel.kind, item));
    const content = h('div', { class: 'sb-inspector-content' }, fields);
    inspector.replaceChildren(content);
    if (animate) {
      inspector.scrollTop = 0;
      reveal(content);
    }
  };
  const select = (kind, index) => {
    if (sel && sel.kind === kind && sel.index === index) return;
    sel = { kind, index };
    ctx.console.selected = sel;
    for (const [key, el] of rows) el.classList.toggle('sel', key === `${kind}:${index}`);
    drawInspector(true);
  };

  const inCol = h('div', { class: 'sb-patch-in' });
  const outCol = h('div', { class: 'sb-patch-out' });
  const tracks = h('div', { class: 'sb-patch' }, inCol, h('div', { class: 'sb-patch-gap' }), outCol);
  const setBusy = (busy) => {
    ctx.console.adding = busy;
    tracks.inert = busy;
    picker.button.disabled = busy;
    undo.disabled = busy;
  };
  const picker = trackPicker(scope, ctx, setBusy);
  const announcement = h('span', { class: 'sb-hint', role: 'status' }, ctx.console.notice || '');
  const removed = new Map([
    ...ctx.allStrips.filter((item) => item.removed).map((item) => [`strip:${item.index}`, { kind: 'strip', item }]),
    ...ctx.allBuses.filter((item) => item.removed).map((item) => [`bus:${item.index}`, { kind: 'bus', item }]),
  ]);
  const orderedRemovals = (ctx.console.undoTracks || []).filter((id) => removed.has(id));
  const pendingRemovals = ctx.console.undoTracks = [
    ...[...removed.keys()].filter((id) => !orderedRemovals.includes(id)), ...orderedRemovals,
  ];
  const last = removed.get(pendingRemovals.at(-1));
  const undoTitle = last && (last.kind === 'strip' ? stripName(store, last.item) : busName(store, last.item));
  const undo = h('button', { type: 'button', class: 'sb-btn', hidden: !pendingRemovals.length, onclick: () => {
    if (last) edit('restore', last.kind, last.item.index);
  }, title: undoTitle }, t('ui.console.undo_remove'));
  const edit = async (action, kind, index, label) => {
    if (ctx.console.adding) return;
    setBusy(true);
    try {
      const reply = action === 'rename'
        ? await ctx.conn.request('set', { path: `${kind}[${index}].label`, value: label })
        : await ctx.conn.request('track_edit', { action, kind, index });
      if (!reply.ok) { announcement.textContent = reply.error || t('ui.status.disconnected'); return; }
      if (action === 'remove') pendingRemovals.push(`${kind}:${index}`);
      if (action === 'restore') pendingRemovals.pop();
      if (action === 'remove' && ctx.console.selected?.kind === kind && ctx.console.selected.index === index)
        ctx.console.selected = null;
      if (action !== 'remove') ctx.console.selected = { kind: reply.kind || kind, index: reply.index ?? index };
      ctx.console.notice = action === 'duplicate' ? t('ui.console.duplicate_muted') : '';
      await ctx.refreshLayout();
      if (action === 'remove') document.querySelector('.sb-track-undo')?.focus();
    } finally { setBusy(false); }
  };
  undo.classList.add('sb-track-undo');
  const closeMenu = (event) => {
    for (const menu of tracks.querySelectorAll('.sb-track-menu[open]')) if (!menu.contains(event.target)) menu.open = false;
  };
  document.addEventListener('pointerdown', closeMenu);
  scope.add(() => document.removeEventListener('pointerdown', closeMenu));
  const keys = [...ctx.allTracks];
  let dragging = '', marked = null;
  const clearDrop = () => { marked?.removeAttribute('data-drop'); marked = null; };
  const saveOrder = (from, to, after) => {
    const current = orderedTracks(store.get('ui.track_order'), keys);
    const next = moveTrack(current, from, to, after);
    if (next !== current) store.set('ui.track_order', next.join(','));
  };
  const make = (kind, item) => {
    const el = trackRow(scope, ctx, kind, item, select);
    const key = `${kind}:${item.index}`;
    const move = t('ui.console.reorder_track');
    const handle = h('button', { type: 'button', class: 'sb-track-drag', draggable: true, 'aria-label': move, title: move,
      'data-focus': 'move-' + key, 'aria-keyshortcuts': 'Alt+ArrowUp Alt+ArrowDown' }, '⠿');
    const localName = kind === 'strip' ? stripName(store, item) : busName(store, item);
    el.querySelector('.sb-track-btns').append(h('div', { class: 'sb-track-utilities' },
      trackActions(ctx, kind, item, select, edit, localName), handle));
    rows.set(key, el);
    if (sel && sel.kind === kind && sel.index === item.index) el.classList.add('sel');
    handle.addEventListener('dragstart', (event) => {
      dragging = key;
      event.dataTransfer.setData('text/plain', key);
      event.dataTransfer.effectAllowed = 'move';
      event.dataTransfer.setDragImage(el, 22, 24);
    });
    handle.addEventListener('dragend', () => { dragging = ''; clearDrop(); });
    const insertAfter = (event) => {
      const rect = el.getBoundingClientRect();
      return event.clientY > rect.top + rect.height / 2;
    };
    el.addEventListener('dragover', (event) => {
      if (!dragging || dragging === key || dragging.split(':')[0] !== kind) { clearDrop(); return; }
      event.preventDefault();
      clearDrop();
      marked = el;
      el.dataset.drop = insertAfter(event) ? 'after' : 'before';
    });
    el.addEventListener('drop', (event) => {
      if (!dragging || dragging.split(':')[0] !== kind) return;
      event.preventDefault();
      clearDrop();
      saveOrder(dragging, key, insertAfter(event));
    });
    el.addEventListener('keydown', (event) => {
      if (!event.altKey || !['ArrowUp', 'ArrowDown'].includes(event.key)) return;
      const visible = orderedTracks(store.get('ui.track_order'), keys).filter((k) => rows.has(k));
      const after = event.key === 'ArrowDown';
      const target = visible.filter((k) => k.startsWith(kind + ':'))[visible.filter((k) => k.startsWith(kind + ':')).indexOf(key) + (after ? 1 : -1)];
      if (target) { event.preventDefault(); saveOrder(key, target, after); }
    });
  };
  strips.forEach((s) => make('strip', s));
  buses.forEach((b) => make('bus', b));
  let cables = null;
  const place = (order) => {
    for (const key of orderedTracks(order, keys)) if (rows.has(key)) (key.startsWith('strip:') ? inCol : outCol).append(rows.get(key));
    cables?.redraw();
  };
  scope.add(store.watch('ui.track_order', (order) => {
    const active = document.activeElement;
    place(order);
    if (active && tracks.contains(active)) active.focus({ preventScroll: true });
  }));
  place(store.get('ui.track_order'));
  cables = cableLayer(scope, { root: tracks, store, hub: ctx.hub, strips, buses,
    nameOf: (kind, item) => kind === 'strip' ? stripName(store, item) : busName(store, item), rail: (item) => RAIL[item.index % RAIL.length],
    label: t('ui.console.bus_assignment') });
  tracks.append(cables.el);

  drawInspector();
  return h('div', { class: 'sb-console sb-design-tracks' },
    h('div', { class: 'sb-tracklist sb-scroll' }, h('div', { class: 'sb-track-tools' }, picker.button, undo, announcement), tracks, picker.backdrop, picker.dialog), inspector);
}

function recorderBar(scope, ctx) {
  const { conn, store, hub } = ctx;
  const buses = ctx.allBuses.filter((bus) => !bus.removed);
  const source = h('select', { class: 'sb-sel sb-rec-src', 'aria-label': paramLabel('recorder.source') },
    buses.map((b) => h('option', { value: `bus:${b.index}` }, busName(store, b))),
    h('option', { value: 'strips' }, enumLabel('recorder.source', 'strips')),
    h('option', { value: 'composite' }, enumLabel('recorder.source', 'composite')));
  const showSource = () => {
    const mode = store.get('recorder.source', 'bus');
    const bus = store.get('recorder.bus', 0);
    source.value = mode === 'bus' ? `bus:${buses.some((item) => item.index === bus) ? bus : 0}` : mode;
  };
  source.addEventListener('change', async () => {
    const mode = source.value;
    if (mode.startsWith('bus:')) {
      await store.set('recorder.bus', Number(mode.slice(4)));
      await store.set('recorder.source', 'bus');
    } else await store.set('recorder.source', mode);
  });
  scope.add(store.watch('recorder.bus', showSource));
  scope.add(store.watch('recorder.source', showSource));
  showSource();
  const tape = cassette(scope, { conn, hub, store }, source);
  const details = h('label', { class: 'sb-details-toggle' }, h('input', { type: 'checkbox', class: 'sb-switch', role: 'switch', checked: ctx.details }), t('ui.console.details'));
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
      tape.message(r.ok ? r.file : (r.error || ''));
    } }, `${t('app.sb.replay')}: ${t('ui.action.save')}`);
  }
  return h('div', { class: 'sb-toolbar', role: 'toolbar', 'aria-label': t('ui.recorder.title') },
    tape.el, replayBtn, details);
}

// Simple view: only what is in use – channels with a device, the first buses, no processing bars.
// The "Details" switch shows everything.
export function simplify(ctx) {
  const { store } = ctx;
  const live = (ctx.status.driver?.endpoints ?? 0) > 0 || (ctx.status.driver?.vb_cable ?? 0) > 0;
  const pinned = new Set(String(store.get('ui.pinned_tracks', '')).split(','));
  const used = ctx.strips.filter((s) => !s.virtual && store.get(`strip[${s.index}].in.device`, ''));
  const strips = ctx.strips.filter((s) => (s.virtual ? live || store.get(`strip[${s.index}].in.device`, '') :
    used.length === 0 || used.includes(s)) || pinned.has(`strip:${s.index}`));
  const hardware = ctx.buses.filter((b) => b.type !== 'virtual');
  const virtual = ctx.buses.filter((b) => b.type === 'virtual');
  const buses = [...hardware.filter((b, i) => i === 0 || store.get(`bus[${b.index}].out.device`, '') || pinned.has(`bus:${b.index}`)),
    ...virtual.filter((b, i) => i === 0 || live || store.get(`bus[${b.index}].out.device`, '') || pinned.has(`bus:${b.index}`))];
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
  ctx = { ...ctx,
    allStrips: ctx.strips, allBuses: ctx.buses,
    strips: ctx.strips.filter((s) => !s.removed && ctx.store.get(`strip[${s.index}].visible`, true)),
    buses: ctx.buses.filter((b) => !b.removed && ctx.store.get(`bus[${b.index}].visible`, true)),
  };
  const allTracks = [
    ...ctx.allStrips.filter((s) => !s.virtual).map((s) => `strip:${s.index}`),
    ...ctx.allStrips.filter((s) => s.virtual).map((s) => `strip:${s.index}`),
    ...ctx.allBuses.filter((b) => b.type !== 'virtual').map((b) => `bus:${b.index}`),
    ...ctx.allBuses.filter((b) => b.type === 'virtual').map((b) => `bus:${b.index}`),
  ];
  if (!details) ctx = { ...ctx, ...simplify(ctx) };
  ctx = { ...ctx, details, allTracks };
  const scenes = hasApp(ctx, 'sb.scenes') ? scenesBar(scope, ctx) : null;
  const body = designTracks(scope, ctx);
  return h('div', { class: 'sb-console-wrap' }, recorderBar(scope, ctx), scenes, body);
}

export { tp };
