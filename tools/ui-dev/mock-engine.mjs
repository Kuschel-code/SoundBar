// Mock engine for UI development without the C++ engine (no dependencies, Node ≥ 20).
//   node tools/ui-dev/mock-engine.mjs [--port 41899]
// Serves ui/ and speaks the control protocol subset the UI uses (hello, get, set, subscribe, script,
// status, devices, meters, i18n, apps). Token: "dev". Open http://127.0.0.1:41899/?token=dev

import { createServer } from 'node:http';
import { createHash } from 'node:crypto';
import { readFileSync, readdirSync, existsSync } from 'node:fs';
import { join, extname, normalize } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(fileURLToPath(new URL('.', import.meta.url)), '..', '..');
const UI = join(ROOT, 'ui');
const I18N = join(ROOT, 'i18n');
const port = Number(process.argv[process.argv.indexOf('--port') + 1]) || 41899;
const TOKEN = process.env.SOUNDBAR_MOCK_TOKEN || 'dev';

// ─── Parameters ──────────────────────────────────────────────────────────────
let STRIPS = 8, BUSES = 8;
const values = new Map();
const defaults = (key) => {
  if (/^strip\[\d+\]\.route\[(\d+)\]$/.test(key)) return [true, false, false, false, false, true, false, false][Number(RegExp.$1)] ?? false;
  if (/^strip\[(\d+)\]\.type$/.test(key)) return Number(RegExp.$1) < 5 ? 'hardware' : 'virtual';
  if (/^bus\[(\d+)\]\.type$/.test(key)) return Number(RegExp.$1) < 5 ? 'hardware' : 'virtual';
  if (/\.(mute|solo|mono)$/.test(key) && key.startsWith('strip')) return false;
  if (/^bus\[\d+\]\.mono$/.test(key)) return 'off';
  if (/\.(mute|removed)$/.test(key) || key === 'recorder.loop') return false;
  if (/\.(gain|layer\[\d+\])$/.test(key)) return 0;
  if (/\.label$/.test(key) || /device$/.test(key)) return '';
  if (/\.(amount|x|trim)$/.test(key)) return 0;
  if (/^strip\[\d+\]\.limit$/.test(key)) return 12;
  if (/\.eq\.on$/.test(key)) return false;
  if (/cell\[(\d+)\]\.freq$/.test(key)) return [80, 250, 800, 2500, 6000, 12000][Number(RegExp.$1)] ?? 1000;
  if (/cell\[\d+\]\.gain$/.test(key)) return 0;
  if (key === 'recorder.bus') return 0;
  if (key === 'recorder.source') return 'bus';
  if (key === 'ui.track_order' || key === 'ui.pinned_tracks') return '';
  if (/^strip\[\d+\]\.in\.channels$/.test(key)) return 2;
  return { 'ui.console_design': 'strips', 'ui.theme': 'dark', 'ui.accent': '#7FA7E8', 'ui.scale': 100, 'ui.density': 'compact',
    'app.language': 'system', 'engine.sr': 48000, 'engine.sr_source': 'a1' }[key];
};
const allKeys = () => {
  const keys = [];
  for (let s = 0; s < STRIPS; s++) {
    for (const f of ['type', 'label', 'gain', 'removed', 'mute', 'solo', 'mono', 'in.device', 'in.source', 'in.channels', 'in.trim', 'gate.amount', 'comp.amount', 'pan.x', 'limit', 'eq.on']) keys.push(`strip[${s}].${f}`);
    for (let c = 0; c < 6; c++) keys.push(`strip[${s}].eq.ch[0].cell[${c}].gain`, `strip[${s}].eq.ch[0].cell[${c}].freq`);
    for (let b = 0; b < BUSES; b++) keys.push(`strip[${s}].route[${b}]`, `strip[${s}].layer[${b}]`);
  }
  for (let b = 0; b < BUSES; b++) for (const f of ['type', 'label', 'gain', 'removed', 'mute', 'mono', 'out.device']) keys.push(`bus[${b}].${f}`);
  keys.push('recorder.bus', 'recorder.source', 'recorder.loop', 'ui.track_order', 'ui.pinned_tracks', 'ui.console_design', 'ui.theme', 'ui.accent', 'ui.scale', 'ui.density', 'ui.welcome_done', 'app.language', 'engine.sr', 'engine.sr_source');
  return keys;
};
// Parameter model (build/generated/params.json from model/generate.py) for defaults and the schema op.
const PARAMS_FILE = join(ROOT, 'build', 'generated', 'params.json');
const PARAMS = existsSync(PARAMS_FILE) ? JSON.parse(readFileSync(PARAMS_FILE, 'utf8')).params : [];
const specOf = (key) => PARAMS.find((p) => p.path === key.replace(/\[\d+\]/g, '[]'));
const countOf = (b) => (typeof b.count === 'number' ? b.count : b.count === 'strip' ? STRIPS : b.count === 'bus' ? BUSES : 2);
function specDefault(key) {
  const p = specOf(key);
  if (!p) return undefined;
  const idx = [...key.matchAll(/\[(\d+)\]/g)].map((m) => Number(m[1]));
  let d = p.def;
  if (Array.isArray(d) && p.dims > 0 && p.type !== 'string') {
    const i = idx[idx.length - 1];
    if (i < d.length) d = d[i];
    else try { d = JSON.parse(p.def_more); } catch { d = p.def_more; }
  }
  if (typeof d === 'string' && idx.length) d = d.replace('{n}', String(idx[idx.length - 1] + 1));
  return d;
}
function expand(pattern) {
  const idx = [...pattern.matchAll(/\[(\*|\d+)\]/g)].map((m) => (m[1] === '*' ? null : Number(m[1])));
  const tmpl = pattern.replace(/\[(\*|\d+)\]/g, '[]');
  const out = [];
  for (const p of PARAMS) {
    if (p.path !== tmpl && !p.path.startsWith(tmpl + '.')) continue;
    if (idx.length > p.dims) continue;
    const rec = (d, cur) => {
      if (d === p.dims) { let i = 0; out.push(p.path.replace(/\[\]/g, () => `[${cur[i++]}]`)); return; }
      if (d < idx.length && idx[d] !== null) { rec(d + 1, [...cur, idx[d]]); return; }
      for (let v = 0; v < countOf(p.bounds[d] || { count: 1 }); v++) rec(d + 1, [...cur, v]);
    };
    rec(0, []);
  }
  return out;
}
function schema(paths) {
  const params = {};
  for (const pat of paths || []) for (const key of expand(pat)) {
    const p = specOf(key);
    const d = { type: p.type, name: p.name, step: p.step ?? 0 };
    if (p.unit) d.unit = p.unit;
    if (p.range) [d.min, d.max] = p.range;
    if (p.hard) [d.hard_min, d.hard_max] = p.hard;
    if (p.values) d.values = Array.isArray(p.values) ? p.values.map((v) => (typeof v === 'object' ? v.key : v)) : Object.keys(p.values);
    for (const f of ['allowed', 'presets', 'note']) if (p[f] !== undefined) d[f] = p[f];
    if (p.special) d.special = Object.entries(p.special).map(([value, label]) => ({ value: Number(value), label }));
    params[key] = d;
  }
  return { ok: true, params };
}
const get = (k) => (values.has(k) ? values.get(k) : defaults(k) ?? specDefault(k));
const match = (pattern, key) => {
  const re = new RegExp('^' + pattern.replace(/[.]/g, '\\.').replace(/\[\*\]/g, '\\[\\d+\\]').replace(/\[(\d+)\]/g, '\\[$1\\]') + '(\\.|\\[|$)');
  return re.test(key);
};
const canonical = (name) => name.replace(/\((\d+)\)/g, '[$1]').replace(/^Strip/i, 'strip').replace(/^Bus/i, 'bus').replace(/\.(\w+)/g, (m, w) => '.' + w.toLowerCase());

// ─── i18n ────────────────────────────────────────────────────────────────────
const load = (f) => JSON.parse(readFileSync(join(I18N, f), 'utf8'));
const langIndex = existsSync(join(I18N, 'languages.json')) ? load('languages.json').languages : [];
function i18n(requested) {
  let lang = requested || get('app.language');
  if (!lang || lang === 'system') lang = (process.env.LANG || 'en').split(/[._]/)[0];
  const base = load('en.json').strings;
  const available = appState.get('sb.language-pack')?.enabled ? langIndex : [];
  const info = available.find((l) => l.code.toLowerCase() === lang.toLowerCase()) || available.find((l) => l.code.split('-')[0] === lang.split('-')[0]);
  const strings = { ...base };
  if (info) Object.assign(strings, load(info.code + '.json').strings);
  return { ok: true, language: info ? info.code : 'en', rtl: info?.direction === 'rtl', plural: info ? info.plural : 'one', strings,
    languages: [{ code: 'en', name: 'English', native: 'English' }, ...available.map((l) => ({ code: l.code, name: l.name, native: l.native, rtl: l.direction === 'rtl' }))] };
}

// ─── Apps (from the English catalog) ─────────────────────────────────────────
const appState = new Map();
const packages = readdirSync(join(ROOT, 'apps'), { withFileTypes: true }).filter((entry) => entry.isDirectory() && entry.name.startsWith('sb.'))
  .map(({ name: id }) => {
    const manifest = readFileSync(join(ROOT, 'apps', id, 'app.toml'), 'utf8');
    return { id, category: /^category\s*= "([^"]+)"/m.exec(manifest)?.[1] || 'tools' };
  });
function apps() {
  const base = load('en.json').strings;
  return { ok: true, signed: true, apps: packages.map(({ id, category }) => ({ id, name: base['app.' + id], summary: base['app.' + id + '.summary'], category,
    latest: '1.0.0', size: 1800, ...(appState.get(id) || { state: 'available' }) })) };
}

// ─── WebSocket ───────────────────────────────────────────────────────────────
const clients = new Set();
function frame(text) {
  const p = Buffer.from(text);
  const head = p.length < 126 ? Buffer.from([0x81, p.length]) : p.length < 65536 ? Buffer.from([0x81, 126, p.length >> 8, p.length & 255])
    : Buffer.concat([Buffer.from([0x81, 127]), (() => { const b = Buffer.alloc(8); b.writeBigUInt64BE(BigInt(p.length)); return b; })()]);
  return Buffer.concat([head, p]);
}
function broadcast(key, value, source) {
  for (const c of clients) if (c.subs.some((p) => match(p, key))) c.sock.write(frame(JSON.stringify({ ev: 'changed', path: key, value, source })));
}
function set(key, value, source) {
  values.set(key, value);
  broadcast(key, value, source);
  return { ok: true, path: key, value };
}
let phase = 0;
let macros = [{ label: 'Talk', mode: 'push', hotkey: 'Ctrl+F1', on: 'Strip(0).Mute = 0', off: 'Strip(0).Mute = 1' }, { label: 'Music down', mode: 'toggle', on: 'Bus(0).Gain = -20', off: 'Bus(0).Gain = 0', color: '#e0b050' }];
const profiles = new Map();
const playingPads = new Set();
let padTicket = 0, padUpload;
const soundboardRunning = () => appState.get('sb.soundboard')?.state === 'installed' && appState.get('sb.soundboard')?.enabled;
const padBase = (pad) => `soundboard.page[0].pad[${pad}].`;
function importPad(req) {
  const error = { ok: false, error: 'soundboard_file_error' };
  if (!soundboardRunning()) return error;
  if (req.action === 'begin') {
    padUpload = { ticket: ++padTicket, request: req, offset: 0 };
    return { ok: true, ticket: padTicket };
  }
  if (!padUpload || padUpload.ticket !== req.ticket) return error;
  if (req.action === 'cancel') {
    padUpload = undefined;
    return { ok: true };
  }
  if (req.action === 'chunk') {
    if (padUpload.offset !== req.offset) return error;
    padUpload.offset += Buffer.from(req.pcm, 'base64').length / 4;
    return { ok: true };
  }
  if (req.action !== 'commit' || padUpload.offset !== padUpload.request.frames) return error;
  const { pad, title } = padUpload.request;
  set(padBase(pad) + 'file', 'SoundBar/Soundboard/pad-' + pad + '.wav', 'soundboard');
  set(padBase(pad) + 'label', title, 'soundboard');
  padUpload = undefined;
  return { ok: true };
}
let testDev = null;
const rec = { on: false, t0: 0, take: 0, seconds: 0 };
const newDeck = () => ({ title: '', bpm: 0, speed: 1, duration: 0, seconds: 0, playing: false, cue: 0, volume: 1, waveform: [], at: Date.now() });
let dj = { strip: -1, crossfader: 0, decks: [newDeck(), newDeck()], uploads: [] };
let djTicket = 0;
const djRunning = () => appState.get('sb.dj')?.state === 'installed' && appState.get('sb.dj')?.enabled;
const djPrefix = () => `strip[${dj.strip}].`;
const djVisible = () => dj.strip >= 0 && !get(djPrefix() + 'removed');
function djSnapshot(waveform = false) {
  const decks = dj.decks.map((deck) => {
    const now = Date.now();
    if (deck.playing) {
      deck.seconds = Math.min(deck.duration, deck.seconds + (now - deck.at) / 1000 * deck.speed);
      if (deck.seconds === deck.duration) deck.playing = false;
    }
    deck.at = now;
    const { at, waveform: peaks, ...snapshot } = deck;
    return waveform ? { ...snapshot, waveform: peaks } : snapshot;
  });
  const bus = djVisible() ? Array.from({ length: BUSES }, (_, index) => index)
    .find((index) => !get(`bus[${index}].removed`) && get(djPrefix() + `route[${index}]`)) ?? -1 : -1;
  return { strip: dj.strip, bus, crossfader: dj.crossfader, decks };
}
function djRequest(req, client) {
  const { action = 'status', deck: index } = req;
  const ok = (fields) => ({ ok: true, ...fields });
  const error = (code) => ({ ok: false, error: code });
  if (!djRunning()) return error('app_required');
  if (action === 'route' || (action === 'begin' && !djVisible())) {
    const bus = req.bus ?? 0;
    if (bus < 0 || bus >= BUSES || get(`bus[${bus}].removed`)) return error('output_unavailable');
    if (!djVisible() && rec.on) return error('recording_active');
    if (dj.strip < 0) {
      dj.strip = handle({ op: 'track_add', kind: 'input', device: '' }, client).index;
      set(djPrefix() + 'type', 'player', 'dj');
      set(djPrefix() + 'label', 'DJ', 'dj');
      set(djPrefix() + 'in.source', 'soundbar:dj', 'dj');
    }
    set(djPrefix() + 'removed', false, 'dj');
    for (let b = 0; b < BUSES; b++) set(djPrefix() + `route[${b}]`, b === bus, 'dj');
  }
  if (action === 'status' || action === 'route') return ok(djSnapshot(req.waveform));
  if (action === 'crossfader') {
    dj.crossfader = req.value;
    return ok(djSnapshot());
  }
  if (action === 'begin') {
    const ticket = ++djTicket;
    dj.uploads[index] = { ticket, req, received: 0 };
    return ok({ ticket });
  }
  if (['chunk', 'commit', 'cancel'].includes(action)) {
    const upload = dj.uploads[index];
    if (!upload || req.ticket !== upload.ticket) return error('upload_expired');
    if (action === 'chunk') {
      if (req.offset !== upload.received) return error('file_error');
      upload.received += Buffer.from(req.pcm, 'base64').length / 2;
      return ok();
    }
    if (action === 'commit') {
      const file = upload.req;
      if (upload.received !== file.frames * 2) return error('file_error');
      dj.decks[index] = { ...newDeck(), title: file.title, bpm: file.bpm,
        waveform: file.waveform, duration: file.frames / file.sample_rate };
    }
    delete dj.uploads[index];
    return ok(djSnapshot(action === 'commit'));
  }
  djSnapshot();
  const deck = dj.decks[index];
  if (!deck?.duration && action !== 'volume' && action !== 'eject') return error('deck_empty');
  switch (action) {
    case 'play':
      if (deck.seconds >= deck.duration) deck.seconds = 0;
      deck.playing = true;
      break;
    case 'pause': deck.playing = false; break;
    case 'seek': deck.seconds = req.seconds; break;
    case 'set_cue': deck.cue = deck.seconds; break;
    case 'cue': deck.seconds = deck.cue; deck.playing = false; break;
    case 'eject': dj.decks[index] = newDeck(); break;
    case 'speed': case 'bpm': case 'volume': deck[action] = req.value; break;
    default: return error('file_error');
  }
  return ok(djSnapshot(action === 'eject'));
}
function closeDj() {
  if (dj.strip >= 0) set(djPrefix() + 'removed', true, 'dj');
  dj = { ...dj, crossfader: 0, decks: [newDeck(), newDeck()], uploads: [] };
}
function audioPaths() {
  const mockNames = new Map([
    ['mock:in:0', 'Microphone (SM7B)'], ['mock:in:1', 'Line in 3/4'],
    ['mock:cable:0', 'CABLE Input'], ['mock:cable:1', 'CABLE-A Input'], ['app:spotify.exe', 'Spotify'],
    ['asio:mock-studio', 'Studio ASIO'],
  ]);
  const endpoints = (kind, count, field) => Array.from({ length: count }, (_, index) => {
    const key = `${kind}[${index}].`;
    const id = get(key + field);
    if (get(key + 'removed') || !id) return null;
    const api = id.startsWith('asio:') ? 'asio' : id.startsWith('app:') ? 'app' : 'wasapi';
    return { index, id, name: mockNames.get(id) || id, active: true, api, sample_rate: 48000, channels: 2 };
  }).filter(Boolean);
  const outputs = endpoints('bus', BUSES, 'out.device');
  if (!outputs.some((d) => d.index === 0)) outputs.unshift({ index: 0, id: 'mock:out:0', name: 'Mock speakers',
    active: true, api: 'wasapi', sample_rate: 48000, channels: 2 });
  const inputs = endpoints('strip', STRIPS, 'in.device');
  if (djVisible()) inputs.push({ index: dj.strip, id: 'soundbar:dj', name: 'DJ', active: true, api: 'internal', sample_rate: 48000, channels: 2 });
  return { inputs, outputs };
}

function recorderState() {
  return { recording: rec.on, seconds: rec.on ? (Date.now() - rec.t0) / 1000 : rec.seconds,
    preview: rec.take && !rec.on ? `mock-${rec.take}` : '',
    file: rec.take ? `Documents/SoundBar/Recordings/SoundBar_mock_${rec.take}.wav` : '' };
}

function demoRecording(seconds = rec.seconds) {
  const rate = 16000, frames = rate * Math.max(1, Math.ceil(seconds));
  const wave = Buffer.alloc(44 + frames * 2);
  wave.write('RIFF', 0);
  wave.writeUInt32LE(wave.length - 8, 4);
  wave.write('WAVEfmt ', 8);
  wave.writeUInt32LE(16, 16);
  wave.writeUInt16LE(1, 20);
  wave.writeUInt16LE(1, 22);
  wave.writeUInt32LE(rate, 24);
  wave.writeUInt32LE(rate * 2, 28);
  wave.writeUInt16LE(2, 32);
  wave.writeUInt16LE(16, 34);
  wave.write('data', 36);
  wave.writeUInt32LE(wave.length - 44, 40);
  return wave;
}
function handle(req, client) {
  const r = { id: req.id, op: req.op, ok: true };
  switch (req.op) {
    case 'hello': return { ...r, protocol: 1, server: { product: 'SoundBar', version: 'mock' } };
    case 'get': {
      const out = {};
      for (const p of req.paths || []) {
        for (const k of allKeys()) if (match(p, k)) out[k] = get(k);
        for (const k of expand(p)) if (!(k in out)) out[k] = get(k);
      }
      return { ...r, values: out };
    }
    case 'set': return { ...r, ...set(canonical(req.path), req.value, 'ui') };
    case 'subscribe': client.subs = req.paths || []; return { ...r, paths: client.subs };
    case 'script': {
      let applied = 0;
      for (const st of String(req.text).split(/[;\n]/).map((s) => s.trim()).filter(Boolean)) {
        const m = /^(.+?)\s*=\s*(.+)$/.exec(st);
        if (!m) continue;
        let v = m[2].trim();
        v = v === 'true' ? true : v === 'false' ? false : /^-?\d+(\.\d+)?$/.test(v) ? Number(v) : v.replace(/^"|"$/g, '');
        set(canonical(m[1].trim()), v, 'script');
        applied++;
      }
      return { ...r, applied };
    }
    case 'status': return { ...r, running: true, api: 'mock', sample_rate: 48000, strips: STRIPS, buses: BUSES, analyzer_buses: 16,
      audio_paths: audioPaths(), asio: { available: true }, recorder_formats: ['wav', 'bwf', 'aiff', 'flac'],
      apps: [...appState].filter(([, a]) => a.state === 'installed' && a.enabled).map(([id]) => id),
      master: { device: 'Mock speakers', buffer: 480 }, recordings_dir: 'C:\\Program Files\\SoundBar\\Recordings' };
    case 'track_edit': {
      const prefix = `${req.kind}[${req.index}].`;
      if (req.action === 'remove' || req.action === 'restore') {
        set(prefix + 'removed', req.action === 'remove', 'ui');
        return { ...r, kind: req.kind, index: req.index };
      }
      const isStrip = req.kind === 'strip';
      const type = get(prefix + 'type');
      const kind = isStrip ? type === 'virtual' ? 'virtual_input' : 'input' : type === 'virtual' ? 'virtual_output' : 'output';
      const copy = handle({ ...req, op: 'track_add', kind, device: '' }, client);
      const target = `${req.kind}[${copy.index}].`;
      for (const [key, value] of [...values]) {
        if (!key.startsWith(prefix) || /\.(label|in.device|out.device|removed|solo)$/.test(key)) continue;
        set(target + key.slice(prefix.length), value, 'ui');
      }
      const label = get(prefix + 'label');
      if (label) set(target + 'label', label + ' (2)', 'ui');
      set(target + 'mute', true, 'ui');
      return copy;
    }
    case 'track_add': {
      const out = req.kind.endsWith('output');
      const group = out ? 'bus' : 'strip';
      const endpoint = out ? 'out.device' : 'in.device';
      const type = req.kind.startsWith('virtual') ? 'virtual' : req.kind === 'app' ? 'app' : 'hardware';
      const count = out ? BUSES : STRIPS;
      const pinned = get('ui.pinned_tracks');
      const candidates = Array.from({ length: count }, (_, index) => index).filter((i) => !get(`${group}[${i}].removed`));
      const used = candidates.find((i) => req.device && get(`${group}[${i}].${endpoint}`) === req.device);
      if (used !== undefined) return { ...r, kind: group, index: used };
      let index = candidates.find((i) => !(out && i === 0) && !pinned.split(',').includes(`${group}:${i}`) &&
        !get(`${group}[${i}].${endpoint}`) && (get(`${group}[${i}].type`) === type || req.kind === 'app'));
      if (index === undefined) index = out ? BUSES++ : STRIPS++;
      set(`${group}[${index}].type`, type, 'ui');
      set(`${group}[${index}].${endpoint}`, req.device, 'ui');
      set('ui.pinned_tracks', pinned + `${group}:${index},`, 'ui');
      return { ...r, kind: group, index };
    }
    case 'devices': return { ...r, master: { device: 'Mock speakers', buffer: 480 }, sample_rate: 48000, strips: STRIPS, buses: BUSES,
      audio_paths: audioPaths(), devices: [
      { id: 'mock:out:v', name: 'Voicemeeter VAIO3 Input', dir: 'out', default: true, api: 'wasapi', virtual: true, kind: 'line', bus: 'virtual' },
      { id: 'mock:out:0', name: 'Speakers (Realtek Audio)', dir: 'out', api: 'wasapi', kind: 'speakers', bus: 'onboard' },
      { id: 'mock:out:1', name: 'Headset (G733)', dir: 'out', api: 'wasapi', kind: 'headset', bus: 'usb' },
      { id: 'mock:cable:0', name: 'CABLE Input', dir: 'out', api: 'wasapi', virtual: true, kind: 'line', bus: 'virtual' },
      { id: 'mock:cable:1', name: 'CABLE-A Input', dir: 'out', api: 'wasapi', virtual: true, kind: 'line', bus: 'virtual' },
      { id: 'mock:in:0', name: 'Microphone (SM7B)', dir: 'in', default: true, api: 'wasapi', kind: 'microphone', bus: 'usb' },
      { id: 'mock:in:1', name: 'Line in 3/4', dir: 'in', api: 'wasapi', kind: 'line', bus: 'onboard' },
      { id: 'asio:mock-studio', name: 'Studio ASIO', dir: 'in', api: 'asio', kind: 'line', channels: 8 },
      { id: 'asio:mock-studio', name: 'Studio ASIO', dir: 'out', api: 'asio', kind: 'line', channels: 8 },
      { id: 'app:spotify.exe', name: 'Spotify (App)', dir: 'in', api: 'app', kind: 'program', bus: 'running' },
      { id: 'app:opera.exe', name: 'Opera (App)', dir: 'in', api: 'app', kind: 'program', bus: 'running' },
      { id: 'app:youtube.exe', name: 'YouTube (App)', dir: 'in', api: 'app', kind: 'program', bus: 'installed' },
      { id: 'app:chrome.exe', name: 'Google Chrome (App)', dir: 'in', api: 'app', kind: 'program', bus: 'installed' }] };
    case 'update': return { ...r, current: '1.0.0-alpha.8', checking: false, installing: false, available: true, latest: '1.0.0-alpha.9', notes: 'Mock release notes', stage: '', checked_at: Date.now() / 1000 };
    case 'now_playing': {
      const t = (Date.now() / 1000) % 120;
      const on = (Date.now() / 1000) % 40 < 28;
      const sessions = [
        { active: true, playing: on, title: 'Hidden in Shadow', artist: 'Mos Elian', app: 'Spotify.exe', track: 'demo-spotify', position: t, duration: 120, has_thumb: true },
        { active: true, playing: true, title: 'City Walk', artist: 'Demo Channel', app: 'OperaGX', track: 'demo-opera', position: t / 2, duration: 60, has_thumb: true },
      ];
      const cover = (track) => {
        const color = track === 'demo-spotify' ? '#2a3a4a' : '#672f58';
        return 'data:image/svg+xml;utf8,' + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64"><rect width="64" height="64" fill="${color}"/><circle cx="32" cy="26" r="12" fill="#9ab"/><rect x="14" y="42" width="36" height="22" rx="10" fill="#789"/></svg>`);
      };
      if (req.track) return { ...r, track: req.track, ...(req.thumb && sessions.some((s) => s.track === req.track) ? { thumb: cover(req.track) } : {}) };
      return { ...r, available: true, ...sessions[0], ...(req.sessions ? { sessions } : {}),
        ...(req.thumb ? { thumb: cover(sessions[0].track) } : {}) };
    }
    case 'app_icon': return { ...r, icon: '' };
    case 'soundboard_import': return { ...r, ...importPad(req) };
    case 'soundboard': {
      if (req.action === 'play' && get(`soundboard.page[0].pad[${req.pad}].file`)) playingPads.add(req.pad);
      if (req.action === 'stop') playingPads.delete(req.pad);
      if (req.action === 'stop_all') playingPads.clear();
      return { ...r, playing: [...playingPads], errors: {}, enabled: soundboardRunning(), global_hotkeys: true };
    }
    case 'dj': return { ...r, ...djRequest(req, client) };
    case 'meters': {
      phase += 0.15;
      const mix = djVisible() ? djSnapshot() : null;
      const input_peaks = Array.from({ length: STRIPS }, (_, i) =>
        (get(`strip[${i}].in.device`) || i === 5 || (mix?.strip === i && mix.decks.some((d) => d.playing))) && !get(`strip[${i}].removed`) ? -18 + 8 * Math.sin(phase + i) : -144);
      const solo = input_peaks.some((_, i) => get(`strip[${i}].solo`) && !get(`strip[${i}].removed`));
      const lvl = (i) => input_peaks[i] > -144 && !get(`strip[${i}].mute`) && (!solo || get(`strip[${i}].solo`))
        ? input_peaks[i] + Number(get(`strip[${i}].gain`)) : -144;
      const strips = Array.from({ length: STRIPS }, (_, i) => [lvl(i), lvl(i) - 1.5]);
      const buses = Array.from({ length: BUSES }, (_, b) => {
        let m = -144;
        for (let s = 0; s < STRIPS; s++) if (get(`strip[${s}].route[${b}]`)) m = Math.max(m, strips[s][0] + Number(get(`strip[${s}].layer[${b}]`)));
        m = get(`bus[${b}].mute`) ? -144 : m + Number(get(`bus[${b}].gain`));
        return [m, m - 1];
      });
      return { ...r, strips, buses, input_peaks, pre_fader_peaks: input_peaks, recorder: recorderState(), ...(mix ? { dj: mix } : {}) };
    }
    case 'i18n': return { ...r, ...i18n(req.language) };
    case 'schema': return { ...r, ...schema(req.paths) };
    case 'pair_devices': return { ...r, devices: [] };
    case 'device_test': {
      if (req.action === 'start') testDev = { dir: req.dir, device: req.device || req.id };
      if (req.action === 'stop') testDev = null;
      if (!testDev) return { ...r, running: false };
      return { ...r, running: true, device: testDev.device, dir: testDev.dir, sample_rate: 48000, channels: 2,
        peaks: testDev.dir === 'in' ? [-12 - 6 * Math.random(), -15 - 6 * Math.random()] : [] };
    }
    case 'macro': {
      if (req.action === 'set') { macros = req.buttons || []; return { ...r, buttons: macros.length }; }
      if (req.action === 'press' && macros[req.index]?.mode === 'toggle') macros[req.index].state = !macros[req.index].state;
      return { ...r, buttons: macros, hotkeys: true };
    }
    case 'profiles': {
      if (req.action === 'save') { profiles.set(req.name, { name: req.name, saved: new Date().toISOString(), values: Object.fromEntries(values) }); return { ...r, name: req.name }; }
      if (req.action === 'delete') { profiles.delete(req.name); return r; }
      if (req.action === 'load') { for (const [k, v] of Object.entries(profiles.get(req.name)?.values || {})) set(k, v, 'profile'); return r; }
      return { ...r, profiles: [...profiles.values()].map((p) => ({ name: p.name, saved: p.saved })) };
    }
    case 'pair_start': return { ...r, pin: '482913', port };
    case 'midi': return { ...r, ...(req.action === 'devices' ? { inputs: ['Mock MIDI controller'], outputs: ['Mock MIDI controller'] } : { map: { bindings: [] }, learning: req.action === 'learn' }) };
    case 'recorder': {
      if (req.action === 'open_folder') return r;
      if (req.action === 'start' && !rec.on) { rec.on = true; rec.t0 = Date.now(); rec.take++; }
      if (req.action === 'stop' && rec.on) { rec.seconds = (Date.now() - rec.t0) / 1000; rec.on = false; }
      const state = recorderState();
      return { ...r, ...state, ...(state.preview ? { files: [state.file, state.file.replace('.wav', '_Track1.wav')], waveform: Array.from({ length: 96 }, (_, i) =>
        Math.round(12 + 80 * Math.abs(Math.sin(i * 0.41) * Math.sin(i * 0.14)))) } : {}) };
    }
    case 'apps': return { ...r, ...apps() };
    case 'apps_refresh': return r;
    case 'app_install': {
      if (!packages.some((a) => a.id === req.app)) return { ...r, ok: false, error: 'app not in the catalog' };
      const state = appState.get(req.app);
      appState.set(req.app, { ...state, state: state?.state || 'available', busy: true });
      setTimeout(() => appState.set(req.app, { state: 'installed', busy: false, enabled: state?.enabled ?? true, installed: '1.0.0' }), 1100);
      return r;
    }
    case 'app_remove':
      appState.delete(req.app);
      if (req.app === 'sb.dj') closeDj();
      if (req.app === 'sb.soundboard') {
        playingPads.clear();
        padUpload = undefined;
        for (const key of values.keys()) if (key.startsWith('soundboard.')) set(key, specDefault(key), 'app-remove');
      }
      return r;
    case 'app_enable':
      appState.set(req.app, { ...appState.get(req.app), enabled: !!req.enabled });
      if (req.app === 'sb.dj' && !req.enabled) closeDj();
      if (req.app === 'sb.soundboard' && !req.enabled) playingPads.clear();
      return r;
    default: return { ...r, ok: false, error: 'unknown op: ' + req.op };
  }
}

const TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml', '.json': 'application/json' };
const server = createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  if (url.pathname === '/dj-addon.js') {
    if (url.searchParams.get('token') !== TOKEN) { res.writeHead(403).end(); return; }
    if (!djRunning()) { res.writeHead(404).end(); return; }
    res.writeHead(200, { 'Content-Type': 'text/javascript; charset=utf-8', 'Cache-Control': 'no-store' });
    res.end(readFileSync(join(ROOT, 'apps', 'sb.dj', 'ui', 'index.mjs')));
    return;
  }
  if (['/recording-preview', '/soundboard-preview'].includes(url.pathname)) {
    if (url.searchParams.get('token') !== TOKEN) { res.writeHead(403).end(); return; }
    const pad = url.pathname === '/soundboard-preview';
    const available = pad ? soundboardRunning() && get(padBase(Number(url.searchParams.get('pad'))) + 'file') :
      recorderState().preview && url.searchParams.get('id') === recorderState().preview;
    if (!available) { res.writeHead(404).end(); return; }
    const wave = demoRecording(pad ? 5 : rec.seconds);
    const headers = { 'Content-Type': 'audio/wav', 'Accept-Ranges': 'bytes', 'Cache-Control': 'no-store' };
    const range = req.headers.range;
    if (range) {
      const match = /^bytes=(\d+)-(\d*)$/.exec(range);
      const start = match ? Number(match[1]) : wave.length;
      const end = match?.[2] ? Math.min(Number(match[2]), wave.length - 1) : wave.length - 1;
      if (start > end) {
        res.writeHead(416, { 'Content-Range': `bytes */${wave.length}` }).end();
        return;
      }
      res.writeHead(206, { ...headers, 'Content-Length': end - start + 1,
        'Content-Range': `bytes ${start}-${end}/${wave.length}` });
      res.end(wave.subarray(start, end + 1));
      return;
    }
    res.writeHead(200, { ...headers, 'Content-Length': wave.length });
    res.end(wave);
    return;
  }
  const rel = normalize(url.pathname === '/' ? '/index.html' : url.pathname).replace(/^([/\\])+/, '');
  const file = join(UI, rel);
  if (!file.startsWith(UI) || !existsSync(file)) { res.writeHead(404); res.end('not found'); return; }
  res.writeHead(200, { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
  res.end(readFileSync(file));
});
server.on('upgrade', (req, sock) => {
  const url = new URL(req.url, 'http://x');
  if (url.pathname !== '/ws' || url.searchParams.get('token') !== TOKEN) { sock.end('HTTP/1.1 403 Forbidden\r\n\r\n'); return; }
  const accept = createHash('sha1').update(req.headers['sec-websocket-key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
  sock.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
  const client = { sock, subs: [] };
  clients.add(client);
  let buf = Buffer.alloc(0);
  let fragments = [];
  sock.on('data', (d) => {
    buf = Buffer.concat([buf, d]);
    while (buf.length >= 2) {
      const op = buf[0] & 15, final = (buf[0] & 128) !== 0;
      let len = buf[1] & 127, off = 2;
      if (len === 126) { if (buf.length < 4) return; len = buf.readUInt16BE(2); off = 4; }
      else if (len === 127) { if (buf.length < 10) return; len = Number(buf.readBigUInt64BE(2)); off = 10; }
      if (buf.length < off + 4 + len) return;
      const mask = buf.subarray(off, off + 4);
      const payload = Buffer.from(buf.subarray(off + 4, off + 4 + len).map((b, i) => b ^ mask[i % 4]));
      buf = buf.subarray(off + 4 + len);
      if (op === 8) { sock.end(); return; }
      if (op !== 1 && op !== 0) continue;
      if (op === 1) fragments = [];
      fragments.push(payload);
      if (!final) continue;
      const message = Buffer.concat(fragments);
      fragments = [];
      let req;
      try { req = JSON.parse(message.toString()); } catch { continue; }
      sock.write(frame(JSON.stringify(handle(req, client))));
    }
  });
  sock.on('close', () => clients.delete(client));
  sock.on('error', () => clients.delete(client));
});
server.listen(port, '127.0.0.1', () => console.log(`mock engine: http://127.0.0.1:${port}/?token=${TOKEN}`));
