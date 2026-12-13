// Settings page: language, console design, appearance, devices and engine – split into categories (side list).

import { h, Scope } from './dom.js';
import { t, paramLabel, enumLabel, availableLanguages, currentLanguage } from './i18n.js';
import { reveal } from './motion.js';
import { deviceSelect, layoutInfo, stripName, busName } from './console.js';
import { paramRows, paramTable, boolChips, schemaFor } from './forms.js';
import { hasApp } from './features.js';
import { vmImportGroup } from './vmimport.js';
import { fold, parameterNote, referenceData, referenceMatches } from './reference.js';

// A choice with a few values is a row of segment buttons; with more it stays a drop-down.
const ACCENTS = ['#7FA7E8', '#5BC0D8', '#A78BFA', '#E879B9', '#A3C85A', '#E89A5A', '#D4C4A0'];

function enumSelect(scope, store, key, values) {
  if (values.length <= 3) {
    const buttons = values.map((v) => h('button', { type: 'button', class: 'sb-seg', 'aria-pressed': 'false', 'data-value': v,
      onclick: () => store.set(key, v) }, enumLabel(key, v)));
    const group = h('div', { class: 'sb-segs', role: 'group', 'aria-label': paramLabel(key), 'data-setting': key }, buttons);
    scope.add(store.watch(key, (v) => { for (const b of buttons) b.setAttribute('aria-pressed', String(b.dataset.value === v)); }));
    return group;
  }
  const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel(key), 'data-setting': key }, values.map((v) => h('option', { value: v }, enumLabel(key, v))));
  sel.addEventListener('change', () => store.set(key, sel.value));
  scope.add(store.watch(key, (v) => { sel.value = v; }));
  return sel;
}

function checkbox(scope, store, key) {
  const on = h('input', { type: 'checkbox', 'aria-label': paramLabel(key), 'data-setting': key });
  on.addEventListener('change', () => store.set(key, on.checked));
  scope.add(store.watch(key, (v) => { on.checked = v !== false; }));
  return on;
}

function row(label, control, hint) {
  return h('div', { class: 'sb-set-row' },
    h('div', null, h('div', { class: 'sb-set-label' }, label), hint ? h('div', { class: 'sb-hint' }, hint) : null),
    h('div', { class: 'sb-set-ctl' }, control));
}

function webRemote(scope, ctx) {
  const { store, conn } = ctx;
  const on = h('input', { type: 'checkbox', 'aria-label': paramLabel('remote.web.on'), 'data-setting': 'remote.web.on' });
  on.addEventListener('change', () => store.set('remote.web.on', on.checked));
  scope.add(store.watch('remote.web.on', (v) => { on.checked = !!v; }));
  const out = h('div', { class: 'sb-hint', role: 'status' });
  const devices = h('ul', { class: 'sb-perms' });
  const refresh = async () => {
    const r = await conn.request('pair_devices');
    devices.replaceChildren(...(r.devices || []).map((d) => h('li', null, d.name, ' ',
      h('button', { type: 'button', class: 'sb-btn', onclick: async () => { await conn.request('pair_revoke', { device: d.id }); refresh(); } }, t('ui.action.remove')))));
    if (!r.ok && r.error) out.textContent = r.error;
  };
  const pair = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    const r = await conn.request('pair_start');
    out.textContent = r.ok ? t('ui.settings.pair_pin', { pin: r.pin, url: `http://<${t('ui.settings.this_pc')}>:${r.port}/pair.html` }) : (r.error || '');
  } }, t('ui.settings.pair_device'));
  refresh();
  return h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.web_remote')),
    row(paramLabel('remote.web.on'), on, t('ui.settings.restart_hint')),
    row(paramLabel('remote.web.bind'), enumSelect(scope, store, 'remote.web.bind', ['localhost', 'lan'])),
    row(t('ui.settings.pair_device'), pair), out, devices);
}

const group = (title, ...body) => h('section', { class: 'sb-set-group' }, h('h2', null, title), body);

function effects(scope, ctx) {
  return group(t('ui.settings.effects'),
    h('h3', null, t('ui.settings.reverb')), paramRows(scope, ctx, ['fx.reverb']),
    h('h3', null, t('ui.settings.delay')), paramRows(scope, ctx, ['fx.delay'], { exclude: ['fx.delay.tap'] }),
    h('h3', null, t('ui.settings.delay_taps')), paramTable(scope, ctx, 'fx.delay.tap[*]', { fields: ['on', 'time', 'gain', 'pan'] }),
    h('h3', null, t('ui.settings.mbcomp')), paramRows(scope, ctx, ['fx.mbcomp.link']),
    paramTable(scope, ctx, 'fx.mbcomp.xover[*]', { rowLabel: (i) => `${i + 1}|${i + 2}` }),
    paramTable(scope, ctx, 'fx.mbcomp.band[*]'),
    h('h3', null, t('ui.settings.ext_fx')), paramTable(scope, ctx, 'fx.ext.slot[*]', { rowLabel: (i) => `FX${i + 1}` }));
}

function busesGroup(scope, ctx, buses) {
  const fields = ['mode', 'mono', 'limit', 'delay'];
  if (hasApp(ctx, 'sb.bass-shaker')) fields.unshift('type');
  return group(t('ui.settings.buses'),
    paramTable(scope, ctx, 'bus[*]', { fields, includeRow: (i) => !buses[i]?.removed,
      rowLabel: (i) => busName(ctx.store, buses[i] || { index: i }) }));
}

// Headphone crossfeed + AutoEQ (Headphones app) and the bass shaker bus type (Bass Shaker app).
function busToolsGroup(scope, ctx, buses) {
  const { store, conn } = ctx;
  const phones = hasApp(ctx, 'sb.headphones'), shaker = hasApp(ctx, 'sb.bass-shaker');
  if (!phones && !shaker) return null;
  const blocks = [];
  for (const b of buses.filter((x) => x.type !== 'virtual' && !x.removed)) {
    const k = (p) => `bus[${b.index}].${p}`;
    const status = h('span', { class: 'sb-hint', role: 'status' });
    blocks.push(h('h3', null, busName(store, b)));
    if (phones) {
      blocks.push(paramRows(scope, ctx, [k('crossfeed'), k('hrtf'), k('autoeq')]),
        h('div', { class: 'sb-row-3' }, h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
          const r = await conn.request('autoeq', { bus: b.index });
          status.textContent = r.ok ? `${r.filters} ✓` : (r.error || '');
        } }, t('ui.action.apply')), status));
    }
    if (shaker && store.get(k('type'), 'hardware') === 'shaker') blocks.push(paramRows(scope, ctx, [k('shaker')]));
  }
  return group([phones ? t('app.sb.headphones') : null, shaker ? t('app.sb.bass-shaker') : null].filter(Boolean).join(' · '), ...blocks);
}

const hiddenRecorderOptions = ['recorder.arm', 'recorder.play_route', 'recorder.play_on_load',
  'recorder.play_gain', 'recorder.sr', 'recorder.bus'];

function recorderGroup(scope, ctx, strips) {
  const { store, status } = ctx;
  const formats = status.recorder_formats || ['wav', 'bwf', 'aiff', 'flac'];
  const exclude = formats.includes('mp3') ? hiddenRecorderOptions : [...hiddenRecorderOptions, 'recorder.mp3_kbps'];
  const rate = h('output', { class: 'sb-mono' }, `${status.sample_rate || '–'} Hz`);
  scope.add(ctx.onDevices(() => { rate.textContent = `${ctx.status.sample_rate || '–'} Hz`; }));
  return group(t('ui.settings.recorder'),
    row(paramLabel('recorder.sr'), rate),
    paramRows(scope, ctx, ['recorder'], { exclude, enumValues: { 'recorder.format': formats },
      hints: { 'recorder.folder': status.recordings_dir || '' } }),
    row(t('ui.settings.recorder_arm'), boolChips(scope, store, 'recorder.arm[*]', strips.length,
      (i) => stripName(store, strips[i]), (i) => !strips[i].removed)),
    h('p', { class: 'sb-hint' }, t('ui.recorder.system_playback')));
}

function advancedGroup(scope, ctx, strips, buses) {
  const deviceOptions = (track, isInput) => {
    const base = `${isInput ? 'strip' : 'bus'}[${track.index}].${isInput ? 'in' : 'out'}.`;
    const name = isInput ? stripName(ctx.store, track) : busName(ctx.store, track);
    const options = [base + 'buffer'];
    if (ctx.status.asio?.available && ctx.store.get(base + 'device', '').startsWith('asio:')) {
      if (isInput) options.push(base + 'asio_ch[*]');
      else if (track.index !== 0) options.push(base + 'asio_first');
    }
    return h('div', null, h('h3', null, name), paramRows(scope, ctx, options, { arrays: true }));
  };
  return [
    group(t('ui.settings.advanced'),
      paramRows(scope, ctx, ['engine.smoothing']),
      ctx.status.asio?.available ? paramRows(scope, ctx, ['engine.asio']) : null),
    group(t('ui.settings.devices'),
      buses.filter((bus) => !bus.removed).map((bus) => deviceOptions(bus, false)),
      strips.filter((strip) => !strip.removed).map((strip) => deviceOptions(strip, true))),
    group(t('param.engine.composite.post'), paramRows(scope, ctx, ['engine.composite'], { arrays: true })),
  ];
}

const ordinarySettings = {
  general: ['app.language', 'ui.theme', 'ui.accent', 'ui.now_playing', 'ui.animations', 'ui.scale'],
  devices: ['bus[].out.device', 'strip[].in.device', 'engine.mute_app_source'],
  engine: ['engine.sr', 'engine.sr_source', 'bus[].mode', 'bus[].mono', 'bus[].limit', 'bus[].delay'],
  advanced: ['engine.smoothing', 'bus[].out.buffer', 'strip[].in.buffer', 'engine.composite.'],
  effects: ['fx.reverb.', 'fx.delay.', 'fx.mbcomp.', 'fx.ext.slot[].'],
  recorder: ['recorder.'],
  network: ['vban.enable', 'vban.midi.', 'vban.serial.', 'vban.video.', 'vban.text.', 'remote.mqtt.', 'remote.web.on', 'remote.web.bind',
    ...['on', 'name', 'ip', 'port', 'route', 'quality'].map((field) => 'vban.in[].' + field),
    ...['on', 'name', 'ip', 'port', 'sr', 'channels', 'bits', 'route'].map((field) => 'vban.out[].' + field)],
  control: ['midi.', 'volkeys.', 'macro.columns'],
  updates: ['update.channel', 'update.mode'],
};

function findSettingCategory(key, { status, store, counts }) {
  if (key.startsWith('engine.asio.')) return status.asio?.available ? 'advanced' : '';
  if (status.asio?.available && (key === 'strip[].in.asio_ch[]' || key === 'bus[].out.asio_first')) {
    const input = key.startsWith('strip');
    const start = input ? 0 : 1;
    for (let i = start; i < (input ? counts.strips : counts.buses); i++) {
      const base = `${input ? 'strip' : 'bus'}[${i}]`;
      if (!store.get(base + '.removed') && store.get(base + (input ? '.in.device' : '.out.device'), '').startsWith('asio:'))
        return 'advanced';
    }
  }
  if (hiddenRecorderOptions.some((name) => key === name || key.startsWith(name + '[')) ||
      (key === 'recorder.mp3_kbps' && !status.recorder_formats?.includes('mp3'))) return '';
  for (const [section, list] of Object.entries(ordinarySettings))
    if (list.some((item) => key === item || (item.endsWith('.') && key.startsWith(item)))) return section;
  return '';
}

function settingsSearch(scope, ctx, labels, content, show) {
  const input = h('input', { class: 'sb-search sb-settings-search', type: 'search',
    placeholder: t('ui.settings.search'), 'aria-label': t('ui.settings.search') });
  const results = h('div', { class: 'sb-settings-results', hidden: true });
  const state = h('p', { class: 'sb-hint', role: 'status' });
  let entries = null, jump = null, disposed = false;
  const go = (entry) => {
    results.hidden = true;
    input.value = '';
    show(entry.section);
    jump?.disconnect();
    const focus = () => {
      const found = [...content.querySelectorAll('[data-setting]')].find((el) =>
        el.dataset.setting.replace(/\[\d+\]/g, '[]') === entry.id);
      if (!found && content.querySelector('[aria-busy="true"]')) return;
      jump?.disconnect();
      if (!found) { content.focus(); return; }
      const target = found.matches('input, button, select, textarea') ? found :
        found.querySelector('input, button, select, textarea') || found;
      found.scrollIntoView({ block: 'center' });
      target.focus({ preventScroll: true });
    };
    jump = new MutationObserver(focus);
    jump.observe(content, { childList: true, subtree: true, attributes: true, attributeFilter: ['aria-busy'] });
    focus();
  };
  const draw = () => {
    const query = input.value.trim();
    results.hidden = !query;
    if (!query) return;
    if (!entries) return;
    const matches = entries.filter((entry) => referenceMatches(entry.search, query)).slice(0, 12);
    state.textContent = matches.length ? '' : t('ui.settings.no_results');
    results.replaceChildren(state, ...matches.map((entry) => h('button', { type: 'button', class: 'sb-set-tab',
      onclick: () => go(entry) }, h('span', null, entry.title), h('small', { class: 'sb-hint' }, labels[entry.section]))));
  };
  input.addEventListener('input', draw);
  input.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') { input.value = ''; draw(); }
    if (event.key === 'ArrowDown') { event.preventDefault(); results.querySelector('button')?.focus(); }
    if (event.key === 'Enter' && !results.hidden) results.querySelector('button')?.click();
  });
  document.addEventListener('pointerdown', closeOutside);
  function closeOutside(event) { if (event.target !== input && !results.contains(event.target)) results.hidden = true; }
  scope.add(() => { disposed = true; jump?.disconnect(); document.removeEventListener('pointerdown', closeOutside); });
  referenceData().then(({ entries: raw }) => {
    if (disposed) return;
    entries = raw.filter((entry) => entry.kind === 'parameter').map((entry) => {
      const direction = entry.id === 'strip[].in.buffer' ? 'group.strip.in' :
        entry.id === 'bus[].out.buffer' ? 'group.bus.out' : '';
      const title = direction ? `${paramLabel(entry.id)} · ${t(direction)}` : paramLabel(entry.id);
      const section = findSettingCategory(entry.id, ctx);
      const search = fold([title, entry.name, entry.id, parameterNote(entry), entry.description, labels[section], ...(entry.aliases || [])].join(' '));
      return { id: entry.id, title, section, search };
    }).filter((entry) => entry.section);
    const title = t('ui.checker.title');
    entries.push({ id: 'device.check', title, section: 'devices', search: fold(`${title} device check test`) });
    draw();
  }).catch(() => {
    if (disposed) return;
    state.textContent = t('ui.reference.error');
    results.replaceChildren(state);
  });
  try {
    if (sessionStorage.getItem('sb-settings-target') === 'device.check') {
      sessionStorage.removeItem('sb-settings-target');
      requestAnimationFrame(() => { if (!disposed) go({ section: 'devices', id: 'device.check' }); });
    }
  } catch { /* storage unavailable */ }
  return h('div', { class: 'sb-settings-search-wrap' }, input, results);
}

function network(scope, ctx) {
  return group(t('ui.settings.network'),
    paramRows(scope, ctx, ['vban.enable']),
    h('h3', null, t('ui.settings.vban_in')),
    paramTable(scope, ctx, 'vban.in[*]', { fields: ['on', 'name', 'ip', 'port', 'route', 'quality'] }),
    h('h3', null, t('ui.settings.vban_out')),
    paramTable(scope, ctx, 'vban.out[*]', { fields: ['on', 'name', 'ip', 'port', 'sr', 'channels', 'bits', 'route'] }),
    h('h3', null, t('ui.settings.vban_midi')), paramRows(scope, ctx, ['vban.midi', 'vban.serial']),
    h('h3', null, t('ui.settings.vban_video')), paramRows(scope, ctx, ['vban.video']), videoPreview(scope, ctx),
    h('h3', null, t('ui.settings.vban_text')),
    h('p', { class: 'sb-hint' }, t('ui.settings.vban_text_hint')),
    paramRows(scope, ctx, ['vban.text']));
}

// Last image of every incoming VBAN video stream (FRAME sub-protocol), refreshed once per second.
function videoPreview(scope, ctx) {
  const box = h('div', { class: 'sb-video' }, h('p', { class: 'sb-hint' }, t('ui.settings.video_none')));
  const poll = async () => {
    const r = await ctx.conn.request('vban_video', { action: 'streams' });
    const streams = r.streams || [];
    if (!streams.length) return;
    const items = await Promise.all(streams.map(async (s) => {
      const f = await ctx.conn.request('vban_video', { action: 'frame', stream: s.stream });
      return h('figure', null, f.ok ? h('img', { src: `data:${f.mime};base64,${f.data}`, alt: s.stream }) : null,
        h('figcaption', { class: 'sb-hint' }, `${s.stream} · ${s.from} · ${s.frames}`));
    }));
    box.replaceChildren(...items);
  };
  poll();
  const id = setInterval(poll, 1000);
  scope.add(() => clearInterval(id));
  return box;
}

const MIDI_MODES = ['absolute', 'toggle', 'momentary', 'push_to_talk'];

function midiGroup(scope, ctx, strips, buses) {
  const { conn, store } = ctx;
  const devSelect = (key) => {
    const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel(key), 'data-setting': key },
      h('option', { value: '' }, t('ui.settings.midi_none')));
    sel.addEventListener('change', () => store.set(key, sel.value));
    scope.add(store.watch(key, (v) => { sel.value = v || ''; }));
    return sel;
  };
  const inSel = devSelect('midi.in_device');
  const outSel = devSelect('midi.out_device');
  conn.request('midi', { action: 'devices' }).then((r) => {
    const fill = (sel, list, key) => {
      for (const name of list || []) sel.append(h('option', { value: name }, name));
      sel.value = store.get(key, '') || '';
    };
    fill(inSel, r.inputs, 'midi.in_device');
    fill(outSel, r.outputs, 'midi.out_device');
  });

  // Targets offered for learning: faders and mutes of every strip and bus.
  const targets = [
    ...strips.flatMap((s) => [[`strip[${s.index}].gain`, stripName(store, s)], [`strip[${s.index}].mute`, stripName(store, s)]]),
    ...buses.flatMap((b) => [[`bus[${b.index}].gain`, busName(store, b)], [`bus[${b.index}].mute`, busName(store, b)]]),
  ];
  const targetLabel = (key) => {
    const f = targets.find(([k]) => k === key);
    return f ? `${f[1]} · ${paramLabel(key)}` : key;
  };
  const target = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.midi_target') }, targets.map(([k]) => h('option', { value: k }, targetLabel(k))));
  const mode = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.midi_mode') }, MIDI_MODES.map((m) => h('option', { value: m }, t('ui.midi_mode.' + m))));
  target.addEventListener('change', () => { mode.value = /\.mute$/.test(target.value) ? 'toggle' : 'absolute'; });
  const status = h('div', { class: 'sb-hint', role: 'status' });
  const list = h('ul', { class: 'sb-perms' });
  let bindings = [];
  const msgText = (b) => `${b.type === 'cc' ? 'CC' : b.type === 'note' ? 'Note' : 'Pitch'} ${b.type === 'pitch' ? '' : b.number} · Ch ${b.channel + 1}`;
  const refresh = async () => {
    const r = await conn.request('midi', { action: 'map' });
    bindings = r.map?.bindings || [];
    list.replaceChildren(...(bindings.length ? bindings.map((b, i) => h('li', null,
      h('span', { class: 'sb-mono' }, msgText(b)), ' → ', targetLabel(b.target), ' (', t('ui.midi_mode.' + b.mode), ') ',
      h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
        await conn.request('midi', { action: 'set_map', map: { format: 1, bindings: bindings.filter((_, j) => j !== i) } });
        refresh();
      } }, t('ui.action.remove')))) : [h('li', { class: 'sb-hint' }, t('ui.settings.midi_empty'))]));
    return r;
  };
  let timer = null;
  scope.add(() => clearInterval(timer));
  const learn = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    const schema = await schemaFor(conn, target.value);
    const spec = schema[target.value] || {};
    const bool = spec.type === 'bool';
    const r = await conn.request('midi', { action: 'learn', target: target.value, mode: mode.value,
      min: bool ? 0 : (spec.min ?? 0), max: bool ? 1 : (spec.max ?? 1) });
    if (!r.ok) { status.textContent = r.error || ''; return; }
    status.textContent = t('ui.settings.midi_learn_wait');
    const until = Date.now() + 1000 * (Number(store.get('midi.learn_timeout', 10)) || 10);
    clearInterval(timer);
    timer = setInterval(async () => {
      const m = await refresh();
      if (!m.learning) { clearInterval(timer); status.textContent = t('ui.settings.midi_learn_done'); }
      else if (Date.now() > until) { clearInterval(timer); await conn.request('midi', { action: 'cancel' }); status.textContent = ''; }
    }, 400);
  } }, t('ui.settings.midi_learn'));
  refresh();
  return group(t('ui.settings.midi'),
    row(paramLabel('midi.in_device'), inSel),
    row(paramLabel('midi.out_device'), outSel),
    paramRows(scope, ctx, ['midi'], { exclude: ['midi.in_device', 'midi.out_device'] }),
    h('h3', null, t('ui.settings.midi_bindings')),
    h('div', { class: 'sb-learn' }, target, mode, learn), status, list);
}

function mqttGroup(scope, ctx) {
  const state = h('div', { class: 'sb-hint', role: 'status' });
  const poll = async () => {
    const r = await ctx.conn.request('status');
    const m = r.mqtt || {};
    state.textContent = !m.on ? '' : m.connected ? t('ui.settings.mqtt_connected') : `${t('ui.settings.mqtt_disconnected')} ${m.error || ''}`;
  };
  poll();
  const id = setInterval(poll, 3000);
  scope.add(() => clearInterval(id));
  return group(t('ui.settings.mqtt'), h('p', { class: 'sb-hint' }, t('ui.settings.mqtt_hint')), paramRows(scope, ctx, ['remote.mqtt']), state);
}

// Auto Latency app: tries smaller and larger buffers on a bus's device and suggests the smallest stable one.
function latencyGroup(scope, ctx, buses) {
  const { conn, store } = ctx;
  const hw = buses.filter((b) => b.type !== 'virtual');
  const sel = h('select', { class: 'sb-sel', 'aria-label': t('app.sb.auto-latency') }, hw.map((b) => h('option', { value: String(b.index) }, busName(store, b))));
  const out = h('ul', { class: 'sb-perms' });
  const info = h('p', { role: 'status' });
  const apply = h('button', { type: 'button', class: 'sb-btn', hidden: true }, t('ui.action.apply'));
  let timer = null;
  const draw = (s) => {
    out.replaceChildren(...(s.results || []).map((r) => h('li', { class: 'sb-mono' }, `${r.buffer} smp · ${r.dropouts} ${r.ok ? '✓' : '✗'}`)));
    info.textContent = s.error || (s.done ? (s.suggestion ? t('ui.latency.suggestion', { size: s.suggestion }) : '') : s.running ? '…' : '');
    apply.hidden = !(s.done && s.suggestion);
    apply.onclick = () => store.set(`bus[${sel.value}].out.buffer`, s.suggestion);
  };
  const poll = async () => { const s = await conn.request('auto_latency', { action: 'status' }); draw(s); if (s.running) timer = setTimeout(poll, 800); };
  scope.add(() => clearTimeout(timer));
  const start = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    await conn.request('auto_latency', { action: 'start', dir: 'out', device: store.get(`bus[${sel.value}].out.device`, '') });
    poll();
  } }, t('ui.checker.start'));
  return group(t('app.sb.auto-latency'), paramRows(scope, ctx, ['engine.auto_latency']), row(t('ui.settings.devices'), sel), h('div', { class: 'sb-row-3' }, start, apply), info, out);
}

// App Routing app: pick a running program for a channel from a list.
function appRoutingGroup(scope, ctx, strips) {
  const { store } = ctx;
  const hw = strips.filter((s) => !s.virtual);
  const list = h('div');
  let running = '';
  const draw = () => {
    const programs = ctx.devices.filter((d) => d.dir === 'in' && d.kind === 'program' && d.bus === 'running');
    const next = JSON.stringify(programs.map((d) => [d.id, d.name]));
    if (next === running || list.contains(document.activeElement)) return;
    running = next;
    const rows = programs.map((d) => {
      const sel = h('select', { class: 'sb-sel', 'aria-label': d.name },
        h('option', { value: '' }, t('ui.console.no_device')), hw.map((s) => h('option', { value: String(s.index) }, stripName(store, s))));
      const current = hw.find((s) => store.get(`strip[${s.index}].in.device`, '') === d.id);
      sel.value = current ? String(current.index) : '';
      sel.addEventListener('change', () => {
        for (const s of hw) if (store.get(`strip[${s.index}].in.device`, '') === d.id) store.set(`strip[${s.index}].in.device`, '');
        if (sel.value !== '') store.set(`strip[${sel.value}].in.device`, d.id);
      });
      return row(d.name, sel);
    });
    list.replaceChildren(...(rows.length ? rows : [h('p', { class: 'sb-hint' }, t('ui.console.group_programs'))]));
  };
  list.addEventListener('focusout', (e) => { if (!list.contains(e.relatedTarget)) queueMicrotask(draw); });
  scope.add(ctx.onDevices(draw));
  draw();
  return group(t('app.sb.app-routing'), list);
}

function updatesGroup(scope, ctx) {
  const { conn } = ctx;
  const info = h('p', { role: 'status' });
  const notes = h('pre', { class: 'sb-changelog' });
  const actions = h('div', { class: 'sb-row-3' });
  let timer = null;
  const draw = (s) => {
    if (!s.ok && !s.current) { info.textContent = s.error || ''; actions.replaceChildren(); return; }
    notes.textContent = s.available ? s.notes || '' : '';
    info.textContent = s.checking ? t('ui.update.checking')
      : s.installing ? t('ui.update.installing')
      : s.stage === 'started' ? t('ui.update.started')
      : s.error ? s.error
      : s.available ? t('ui.update.available', { version: s.latest })
      : s.checked_at ? t('ui.update.up_to_date') : '';
    const buttons = [h('button', { type: 'button', class: 'sb-btn', disabled: s.checking || s.installing, onclick: () => send('check') }, t('ui.action.check_now'))];
    if (s.available && !s.installing && s.stage !== 'started') {
      buttons.unshift(h('button', { type: 'button', class: 'sb-btn sb-primary', onclick: () => send('install') }, t('ui.update.install')));
      buttons.push(h('button', { type: 'button', class: 'sb-btn', onclick: () => send('skip') }, t('ui.update.skip')));
    }
    actions.replaceChildren(...buttons);
  };
  const send = async (action) => { draw(await conn.request('update', { action })); schedule(); };
  const schedule = () => { clearTimeout(timer); timer = setTimeout(async () => { const s = await conn.request('update', { action: 'status' }); draw(s); if (s.checking || s.installing) schedule(); }, 1200); };
  scope.add(() => clearTimeout(timer));
  conn.request('update', { action: 'status' }).then((s) => { draw(s); if (s.checking || s.installing) schedule(); });
  const version = h('p', { class: 'sb-mono' }, '…');
  conn.request('update', { action: 'status' }).then((s) => { version.textContent = t('ui.update.current', { version: s.current || ctx.status.version || '' }); });
  return group(t('ui.update.title'), version, info, notes, actions,
    paramRows(scope, ctx, ['update'], { exclude: ['update.repo', 'update.skip', 'update.wifi_only', 'update.proxy', 'update.delta'] }));
}

function profilesGroup(scope, ctx) {
  const { conn } = ctx;
  const list = h('ul', { class: 'sb-perms' });
  const status = h('div', { class: 'sb-hint', role: 'status' });
  const name = h('input', { class: 'sb-in', placeholder: t('ui.profiles.name'), 'aria-label': t('ui.profiles.name'), maxlength: 80 });
  const refresh = async () => {
    const r = await conn.request('profiles', { action: 'list' });
    const items = (r.profiles || []).sort((a, b) => a.name.localeCompare(b.name));
    list.replaceChildren(...(items.length ? items.map((p) => h('li', null,
      h('strong', null, p.name), ' ', h('span', { class: 'sb-hint' }, p.saved ? new Date(p.saved).toLocaleString() : ''), ' ',
      h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
        const x = await conn.request('profiles', { action: 'load', name: p.name });
        status.textContent = x.ok ? t('ui.profiles.loaded', { name: p.name }) : (x.error || '');
      } }, t('ui.profiles.load')), ' ',
      h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
        if (!confirm(t('ui.profiles.delete_confirm', { name: p.name }))) return;
        await conn.request('profiles', { action: 'delete', name: p.name });
        refresh();
      } }, t('ui.action.remove')))) : [h('li', { class: 'sb-hint' }, t('ui.profiles.empty'))]));
    if (!r.ok && r.error) status.textContent = r.error;
  };
  const save = h('button', { type: 'button', class: 'sb-btn', onclick: async () => {
    const n = name.value.trim();
    if (!n) { name.focus(); return; }
    const r = await conn.request('profiles', { action: 'save', name: n });
    status.textContent = r.ok ? t('ui.profiles.saved', { name: r.name }) : (r.error || '');
    if (r.ok) { name.value = ''; refresh(); }
  } }, t('ui.action.save'));
  refresh();
  return group(t('ui.profiles.title'), h('p', { class: 'sb-hint' }, t('ui.profiles.hint')),
    h('div', { class: 'sb-learn' }, name, save), status, list);
}

function deviceChecker(scope, ctx) {
  const { conn } = ctx;
  const sel = h('select', { class: 'sb-sel', 'aria-label': t('ui.checker.device') });
  let target = '';
  try {
    target = sessionStorage.getItem('sb-device-check-target') || '';
    sessionStorage.removeItem('sb-device-check-target');
  } catch { /* storage unavailable */ }
  let devices = '';
  const updateDevices = () => {
    const next = JSON.stringify(ctx.devices.map((d) => [d.dir, d.id, d.name]));
    if (document.activeElement === sel || devices === next) return;
    devices = next;
    const previous = target || sel.value;
    sel.replaceChildren(...ctx.devices.map((d) => h('option', { value: `${d.dir}|${d.id}` }, `${d.dir === 'in' ? '🎙' : '🔊'} ${d.name}`)));
    if (target || [...sel.options].some((option) => option.value === previous)) sel.value = previous;
    if (sel.value) target = '';
  };
  sel.addEventListener('change', () => { target = ''; });
  sel.addEventListener('blur', updateDevices);
  scope.add(ctx.onDevices(updateDevices));
  updateDevices();
  const tone = h('input', { type: 'number', class: 'sb-in sb-mono', value: 1000, min: 20, max: 20000, step: 1, 'aria-label': t('ui.checker.tone') });
  const status = h('div', { class: 'sb-hint', role: 'status' });
  const meters = h('div', { class: 'sb-check-meters' });
  let timer = null, disposed = false;
  const stop = async () => {
    clearInterval(timer);
    timer = null;
    await conn.request('device_test', { action: 'stop' });
    run.textContent = t('ui.checker.start');
    run.setAttribute('aria-pressed', 'false');
    meters.replaceChildren();
    status.textContent = '';
  };
  const run = h('button', { type: 'button', class: 'sb-btn', 'data-setting': 'device.check', 'aria-pressed': 'false', onclick: async () => {
    if (timer) { stop(); return; }
    if (ctx.deviceCheckStarting) return;
    if (!sel.value) { sel.focus(); return; }
    const [dir, ...rest] = sel.value.split('|');
    run.disabled = ctx.deviceCheckStarting = true;
    let r;
    try {
      r = await conn.request('device_test', { action: 'start', dir, device: rest.join('|'), tone_hz: Number(tone.value) || 1000, level_db: -20 });
      if (disposed && r.ok) await conn.request('device_test', { action: 'stop' });
    } finally { run.disabled = ctx.deviceCheckStarting = false; }
    if (disposed) return;
    if (!r.ok) { status.textContent = r.error || ''; return; }
    run.textContent = t('ui.checker.stop');
    run.setAttribute('aria-pressed', 'true');
    status.textContent = t(dir === 'in' ? 'ui.checker.listening' : 'ui.checker.playing', { device: r.device, rate: r.sample_rate, channels: r.channels });
    timer = setInterval(async () => {
      const s = await conn.request('device_test', { action: 'status' });
      if (disposed || !timer) return;
      if (!s.running) { stop(); return; }
      meters.replaceChildren(...(s.peaks || []).map((db, i) => {
        const pct = Math.max(0, Math.min(100, (db + 60) / 60 * 100));
        return h('div', { class: 'sb-check-row' }, h('span', { class: 'sb-mono' }, `${i + 1}`),
          h('div', { class: 'sb-check-bar' }, h('div', { style: { width: pct + '%' } })), h('span', { class: 'sb-mono' }, db <= -144 ? '−∞' : db.toFixed(1)));
      }));
    }, 150);
  } }, t('ui.checker.start'));
  scope.add(() => {
    disposed = true;
    if (timer) { clearInterval(timer); conn.request('device_test', { action: 'stop' }); }
  });
  return group(t('ui.checker.title'), h('p', { class: 'sb-hint' }, t('ui.checker.hint')),
    row(t('ui.checker.device'), sel), row(t('ui.checker.tone'), tone), h('div', { class: 'sb-learn' }, run), status, meters);
}

export function renderSettings(scope, ctx) {
  const { store } = ctx;

  const lang = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.language'), 'data-setting': 'app.language' },
    h('option', { value: 'system' }, t('ui.settings.language_system')),
    availableLanguages().map((l) => h('option', { value: l.code }, l.native === l.name ? l.native : `${l.native} – ${l.name}`)));
  lang.addEventListener('change', () => store.set('app.language', lang.value));
  scope.add(store.watch('app.language', (v) => {
    lang.value = [...lang.options].some((option) => option.value === v) ? v : currentLanguage();
  }));

  const picker = h('input', { type: 'color', class: 'sb-color', 'aria-label': t('ui.settings.accent_color') });
  picker.addEventListener('change', () => store.set('ui.accent', picker.value));
  const swatches = ACCENTS.map((hex) => h('button', { type: 'button', class: 'sb-accent-dot', style: `--sw:${hex}`, 'aria-label': hex, title: hex,
    'aria-pressed': 'false', 'data-value': hex, onclick: () => store.set('ui.accent', hex) }));
  const accent = h('div', { class: 'sb-accents', role: 'group', 'aria-label': t('ui.settings.accent_color') }, swatches, picker);
  scope.add(store.watch('ui.accent', (v) => {
    const now = (v || ACCENTS[0]).toLowerCase();
    picker.value = now;
    for (const b of swatches) b.setAttribute('aria-pressed', String(b.dataset.value.toLowerCase() === now));
  }));

  const scale = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.scaling') }, [75, 100, 125, 150, 175, 200].map((v) => h('option', { value: v }, v + ' %')));
  scale.addEventListener('change', () => store.set('ui.scale', Number(scale.value)));
  scope.add(store.watch('ui.scale', (v) => { scale.value = String(v); }));

  const { strips, buses } = layoutInfo(store, ctx.counts);
  accent.dataset.setting = 'ui.accent';
  scale.dataset.setting = 'ui.scale';
  const devRows = (sc) => [
    ...buses.filter((b) => !b.removed).map((b) =>
      row(`${busName(store, b)}${b.index === 0 ? ' · ' + t('ui.settings.master_clock') : ''}`,
        deviceSelect(sc, ctx, `bus[${b.index}].out.device`, 'out', { allowDefault: b.index === 0 || b.type === 'virtual' }))),
    ...strips.filter((s) => !s.removed).map((s) =>
      row(stripName(store, s), deviceSelect(sc, ctx, `strip[${s.index}].in.device`, 'in'))),
  ];

  const sections = {
    general: (sc) => [
      h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.general')),
        row(t('ui.settings.language'), lang, t('ui.settings.language_hint'))),
      h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.appearance')),
        row(t('ui.settings.theme'), enumSelect(sc, store, 'ui.theme', ['dark', 'light', 'contrast'])),
        row(t('ui.settings.accent_color'), accent),
        row(paramLabel('ui.now_playing'), checkbox(sc, store, 'ui.now_playing')),
        row(paramLabel('ui.animations'), checkbox(sc, store, 'ui.animations')),
        row(t('ui.settings.scaling'), scale)),
      profilesGroup(sc, ctx),
      hasApp(ctx, 'sb.scenes') ? group(t('app.sb.scenes'), paramRows(sc, ctx, ['scene'])) : null,
      hasApp(ctx, 'sb.vm-import') ? vmImportGroup(sc, ctx, group) : null],
    devices: (sc) => [
      h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.devices')),
        ctx.status.api === 'wasapi' && !(ctx.status.driver?.endpoints > 0)
          ? h('p', { class: 'sb-hint' }, t(ctx.status.driver?.vb_cable > 0 ? 'ui.settings.vb_cable_ok' : 'ui.settings.virtual_mic_hint'))
          : null,
        devRows(sc),
        row(paramLabel('engine.mute_app_source'), checkbox(sc, store, 'engine.mute_app_source'))),
      hasApp(ctx, 'sb.app-routing') ? appRoutingGroup(sc, ctx, strips) : null,
      hasApp(ctx, 'sb.auto-latency') ? latencyGroup(sc, ctx, buses) : null,
      deviceChecker(sc, ctx)],
    engine: (sc) => [
      h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.engine')),
        row(paramLabel('engine.sr_source'), enumSelect(sc, store, 'engine.sr_source', ['a1', 'preferred'])),
        row(paramLabel('engine.sr'), (() => {
          const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel('engine.sr'), 'data-setting': 'engine.sr' },
            [32000, 44100, 48000, 88200, 96000, 176400, 192000].map((v) => h('option', { value: v }, v.toLocaleString() + ' Hz')));
          sel.addEventListener('change', () => store.set('engine.sr', Number(sel.value)));
          sc.add(store.watch('engine.sr', (v) => { sel.value = String(v); }));
          return sel;
        })())),
      busesGroup(sc, ctx, buses), busToolsGroup(sc, ctx, buses)],
    advanced: (sc) => advancedGroup(sc, ctx, strips, buses),
    effects: (sc) => [effects(sc, ctx)],
    recorder: (sc) => [recorderGroup(sc, ctx, strips), hasApp(ctx, 'sb.replay') ? group(t('app.sb.replay'), paramRows(sc, ctx, ['replay'], { arrays: true })) : null],
    network: (sc) => [network(sc, ctx), webRemote(sc, ctx), mqttGroup(sc, ctx)],
    control: (sc) => [midiGroup(sc, ctx, strips, buses), group(t('ui.settings.keys'), paramRows(sc, ctx, ['volkeys', 'macro.columns']))],
    updates: (sc) => [updatesGroup(sc, ctx)],
  };
  // Category names reuse existing, already translated titles where there is one.
  const labels = {
    general: t('ui.settings.general'), devices: t('ui.settings.devices'), engine: t('ui.settings.engine'), effects: t('ui.settings.effects'),
    advanced: t('ui.settings.advanced'), recorder: t('ui.settings.recorder'), network: t('ui.settings.cat_network'), control: t('ui.settings.cat_control'), updates: t('ui.update.title'),
  };
  let current = 'general';
  try { const saved = sessionStorage.getItem('sb-settings-tab'); if (saved && sections[saved]) current = saved; } catch { /* storage unavailable */ }

  const content = h('div', { class: 'sb-set-content sb-scroll', tabindex: -1 });
  const nav = h('nav', { class: 'sb-set-nav', 'aria-label': t('ui.nav.settings') });
  let tabScope = null;
  scope.add(() => { if (tabScope) tabScope.dispose(); });
  const show = (key) => {
    if (tabScope && key === current) return;
    const animate = !!tabScope;
    current = key;
    try { sessionStorage.setItem('sb-settings-tab', key); } catch { /* storage unavailable */ }
    if (tabScope) tabScope.dispose();
    tabScope = new Scope();
    content.replaceChildren(...sections[key](tabScope).filter(Boolean));
    content.scrollTop = 0;
    for (const b of nav.children) b.setAttribute('aria-current', b.dataset.key === key ? 'true' : 'false');
    if (animate) reveal(content);
  };
  for (const key of Object.keys(sections)) {
    nav.append(h('button', { type: 'button', class: 'sb-set-tab', 'data-key': key, onclick: () => show(key) }, labels[key]));
  }
  show(current);
  return h('div', { class: 'sb-settings-page' }, h('h1', { class: 'sb-settings-title' }, t('ui.nav.settings')), settingsSearch(scope, ctx, labels, content, show),
    h('div', { class: 'sb-settings' }, nav, content));
}
