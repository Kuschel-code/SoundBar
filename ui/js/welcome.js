// First-start welcome screen: a water button (a drop falls onto it, a wave spreads across the window),
// then the choice of console design A/B/C and a few looks (theme, accent color).
// The choice is written to ui.console_design / ui.theme / ui.accent; ui.welcome_done keeps it from coming back.

import { h, icons } from './dom.js';
import { t, enumLabel, setCatalog } from './i18n.js';
import { enableDrag, windowButtons } from './winchrome.js';
import { suggest } from './analyze.js';
import { deviceLabel } from './devicelabels.js';
import { layoutInfo, stripName, busName } from './console.js';

const DESIGNS = [
  { key: 'strips', desc: 'ui.welcome.strips_desc' },
  { key: 'matrix', desc: 'ui.welcome.matrix_desc' },
  { key: 'focus', desc: 'ui.welcome.focus_desc' },
];
const LANGUAGES = [['en', 'English'], ['zh-Hans', '简体中文'], ['zh-Hant', '繁體中文'], ['hi', 'हिन्दी'], ['es', 'Español'], ['ar', 'العربية'], ['fr', 'Français'], ['bn', 'বাংলা'], ['pt-BR', 'Português (Brasil)'], ['ru', 'Русский'], ['id', 'Bahasa Indonesia'], ['ur', 'اردو'], ['de', 'Deutsch'], ['ja', '日本語'], ['mr', 'मराठी'], ['vi', 'Tiếng Việt'], ['te', 'తెలుగు'], ['ha', 'Hausa'], ['tr', 'Türkçe'], ['pa', 'ਪੰਜਾਬੀ'], ['sw', 'Kiswahili'], ['fil', 'Filipino'], ['ta', 'தமிழ்'], ['fa', 'فارسی'], ['ko', '한국어'], ['th', 'ไทย'], ['it', 'Italiano'], ['gu', 'ગુજરાતી'], ['pl', 'Polski'], ['uk', 'Українська'], ['nl', 'Nederlands']];

let shown = false;

const reduced = (store) => window.matchMedia('(prefers-reduced-motion: reduce)').matches || store.get('ui.animations', true) === false;
const wait = (ms) => new Promise((r) => setTimeout(r, ms));

// ─── Little drawings of the three designs ────────────────────────────────────

function previewStrips() {
  const bars = [0.7, 0.45, 0.82, 0.3, 0.6];
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    bars.map((v, i) => h('g', null,
      h('rect', { x: 10 + i * 17, y: 10, width: 5, height: 56, rx: 2.5, class: 'sb-pv-track' }),
      h('rect', { x: 10 + i * 17, y: 10 + 56 * (1 - v), width: 5, height: 56 * v, rx: 2.5, class: 'sb-pv-fill' }),
      h('rect', { x: 7 + i * 17, y: 8 + 56 * (1 - v), width: 11, height: 5, rx: 1.5, class: 'sb-pv-knob' }))),
    h('rect', { x: 97, y: 10, width: 13, height: 56, rx: 3, class: 'sb-pv-bus' }));
}

function previewMatrix() {
  const fills = [[1, 0, 0.5, 0], [0, 1, 0, 0.7], [0.4, 0, 1, 0], [0, 0.6, 0, 1]];
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    fills.flatMap((row, r) => row.map((v, c) =>
      h('rect', { x: 14 + c * 24, y: 10 + r * 16, width: 20, height: 12, rx: 3, class: v ? 'sb-pv-fill' : 'sb-pv-track', opacity: v ? 0.35 + v * 0.65 : 1 }))));
}

function previewFocus() {
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    h('rect', { x: 10, y: 10, width: 46, height: 56, rx: 4, class: 'sb-pv-bus' }),
    h('rect', { x: 29, y: 16, width: 8, height: 44, rx: 4, class: 'sb-pv-track' }),
    h('rect', { x: 29, y: 30, width: 8, height: 30, rx: 4, class: 'sb-pv-fill' }),
    h('rect', { x: 25, y: 28, width: 16, height: 6, rx: 2, class: 'sb-pv-knob' }),
    [0, 1, 2, 3].map((i) => h('rect', { x: 66, y: 10 + i * 15, width: 44, height: 11, rx: 3, class: i === 1 ? 'sb-pv-fill' : 'sb-pv-track', opacity: i === 1 ? 0.7 : 1 })));
}

const PREVIEWS = { strips: previewStrips, matrix: previewMatrix, focus: previewFocus };

// ─── The water button ────────────────────────────────────────────────────────

function dropSvg() {
  return h('svg', { class: 'sb-drop', viewBox: '0 0 24 34', width: 24, height: 34, 'aria-hidden': 'true' },
    h('path', { d: 'M12 1 C12 1 3 14 3 22 a9 9 0 0 0 18 0 C21 14 12 1 12 1 Z', fill: 'currentColor' }),
    h('path', { d: 'M8 21 a4.5 4.5 0 0 0 3.5 4.4', fill: 'none', stroke: 'rgba(255,255,255,.55)', 'stroke-width': 1.6, 'stroke-linecap': 'round' }));
}

// Waves that run across the whole window from the middle of the button.
function wave(overlay, button) {
  const r = button.getBoundingClientRect();
  const o = overlay.getBoundingClientRect();
  const cx = r.left + r.width / 2 - o.left;
  const cy = r.top + r.height / 2 - o.top;
  const reach = Math.hypot(Math.max(cx, o.width - cx), Math.max(cy, o.height - cy));
  const rings = [];
  for (let i = 0; i < 5; i++) {
    const ring = h('div', { class: 'sb-wave', style: { left: cx + 'px', top: cy + 'px', '--to': String((reach * 2.1) / 160), '--delay': i * 170 + 'ms' } });
    overlay.append(ring);
    rings.push(ring);
  }
  setTimeout(() => rings.forEach((x) => x.remove()), 2600);
}

function intro(ctx, overlay, next) {
  const { store } = ctx;
  const ripples = [0, 1, 2].map((i) => h('span', { class: 'sb-ripple', style: { '--delay': i * 1.25 + 's' } }));
  const label = h('span', { class: 'sb-drop-label' }, t('ui.welcome.begin'));
  const button = h('button', { type: 'button', class: 'sb-drop-btn' }, label);
  const drop = dropSvg();
  const stage = h('div', { class: 'sb-drop-stage' }, ripples, button, drop);
  let busy = false;
  button.addEventListener('click', async () => {
    if (busy) return;
    busy = true;
    button.disabled = true;
    stage.classList.add('is-pressed');
    if (reduced(store)) { next(); return; }
    stage.classList.add('is-falling');
    await wait(560);
    stage.classList.add('is-impact');
    wave(overlay, button);
    await wait(1250);
    next();
  });
  const root = h('div', { class: 'sb-welcome-step sb-welcome-intro' },
    h('div', { class: 'sb-welcome-logo' }, icons.logo(), h('span', null, 'SoundBar')),
    h('h1', null, t('ui.welcome.title')),
    h('p', { class: 'sb-welcome-sub' }, t('ui.welcome.tagline')),
    stage);
  queueMicrotask(() => button.focus({ preventScroll: true }));
  return root;
}

// ─── Language ────────────────────────────────────────────────────────────────

// Downloads the Language Pack once (the engine falls back to the copy of the installer when offline).
async function installLanguage(ctx, code, say) {
  const { conn, store } = ctx;
  const find = async () => ((await conn.request('apps')).apps || []).find((a) => a.id === 'sb.language-pack');
  let app = await find();
  if (!app || (app.state !== 'installed' && app.state !== 'update')) {
    say(t('ui.state.downloading'));
    let r = await conn.request('app_install', { app: 'sb.language-pack' });
    if (!r.ok) {
      await conn.request('apps_refresh');
      r = await conn.request('app_install', { app: 'sb.language-pack' });
    }
    if (!r.ok) return r.error || 'error';
    for (let i = 0; ; i++) {
      await wait(800);
      app = await find();
      if (app && !app.busy && (app.state === 'installed' || app.state === 'update')) break;
      if (i > 100) return 'timeout';
    }
  }
  store.set('app.language', code);
  const cat = await conn.request('i18n', {});
  if (cat.ok) setCatalog(cat);
  return '';
}

function languageStep(ctx, choice, next) {
  const note = h('p', { class: 'sb-welcome-sub', role: 'status' });
  const grid = h('div', { class: 'sb-lang-grid', role: 'radiogroup', 'aria-label': t('ui.welcome.language_title') },
    LANGUAGES.map(([code, native]) => {
      const b = h('button', { type: 'button', class: 'sb-lang', role: 'radio', lang: code, dir: 'auto', 'aria-checked': String(choice.language === code),
        onclick: () => {
          choice.language = code;
          for (const x of grid.children) x.setAttribute('aria-checked', String(x === b));
        } }, native);
      return b;
    }));
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: async () => {
    go.disabled = true;
    if (choice.language !== 'en') {
      const err = await installLanguage(ctx, choice.language, (m) => { note.textContent = m; });
      if (err) { note.textContent = err; choice.language = 'en'; go.disabled = false; go.textContent = t('ui.welcome.next'); return; }
    } else {
      ctx.store.set('app.language', 'en');
    }
    next();
  } }, t('ui.welcome.next'));
  return h('div', { class: 'sb-welcome-step' }, h('h2', null, t('ui.welcome.language_title')), grid, note, go);
}

// ─── Design ──────────────────────────────────────────────────────────────────

function designStep(ctx, choice, next) {
  const group = h('div', { class: 'sb-design-cards', role: 'radiogroup', 'aria-label': t('ui.welcome.design_title') });
  DESIGNS.forEach((d, i) => {
    const input = h('input', { type: 'radio', name: 'sb-design', value: d.key, class: 'sb-vis-hidden' });
    input.checked = choice.design === d.key;
    input.addEventListener('change', () => { choice.design = d.key; });
    group.append(h('label', { class: 'sb-design-card', style: { '--i': String(i) } }, input,
      h('div', { class: 'sb-design-art' }, PREVIEWS[d.key]()),
      h('div', { class: 'sb-design-name' }, enumLabel('ui.console_design', d.key)),
      h('div', { class: 'sb-design-desc' }, t(d.desc))));
  });
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: next }, t('ui.welcome.next'));
  return h('div', { class: 'sb-welcome-step' },
    h('h2', null, t('ui.welcome.design_title')),
    p(t('ui.welcome.design_hint')),
    group, go);
}

const p = (text) => h('p', { class: 'sb-welcome-sub' }, text);

// ─── "Looking at this PC": which connector has what ──────────────────────────

// The devices SoundBar will use, found from what Windows reports. Applied when the user continues.
export function planDevices(ctx) {
  const { store, devices } = ctx;
  const found = suggest(devices);
  const { strips, buses } = layoutInfo(store, ctx.counts);
  const hwBuses = buses.filter((b) => b.type !== 'virtual');
  const hwStrip = strips.find((s) => !s.virtual);
  const plan = [];
  if (found.a1 && hwBuses[0]) plan.push({ key: `bus[${hwBuses[0].index}].out.device`, label: busName(store, hwBuses[0]), device: found.a1 });
  if (found.a2 && hwBuses[1]) plan.push({ key: `bus[${hwBuses[1].index}].out.device`, label: busName(store, hwBuses[1]), device: found.a2 });
  if (found.mic && hwStrip) plan.push({ key: `strip[${hwStrip.index}].in.device`, label: stripName(store, hwStrip), device: found.mic });
  return plan;
}

function scanStep(ctx, choice, finish) {
  const plan = planDevices(ctx);
  const rows = plan.map((r, i) => h('li', { class: 'sb-scan-row', style: { '--i': String(i) } },
    h('span', { class: 'sb-scan-to sb-mono' }, r.label),
    h('span', { class: 'sb-scan-dev' }, deviceLabel(r.device))));
  choice.plan = plan;
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: finish }, t('ui.welcome.finish'));
  return h('div', { class: 'sb-welcome-step' },
    h('h2', null, t('ui.welcome.scan_title')),
    h('ul', { class: 'sb-scan' }, rows),
    p(t('ui.welcome.scan_hint')), go);
}

// ─── Entry ───────────────────────────────────────────────────────────────────

export function showWelcome(ctx, done) {
  if (shown) return;
  shown = true;
  const { store } = ctx;
  const system = (navigator.language || 'en').toLowerCase();
  const guess = LANGUAGES.find(([c]) => c.toLowerCase() === system) || LANGUAGES.find(([c]) => c.toLowerCase() === system.split('-')[0]) || LANGUAGES[0];
  const choice = { language: guess[0], design: store.get('ui.console_design', 'strips'), plan: [] };
  const dots = h('div', { class: 'sb-welcome-dots', 'aria-hidden': 'true' }, [0, 1, 2, 3].map(() => h('span')));
  const body = h('div', { class: 'sb-welcome-body' });
  const top = h('div', { class: 'sb-welcome-top' });
  enableDrag(top);
  const buttons = windowButtons();
  if (buttons) top.append(buttons);
  const overlay = h('div', { class: 'sb-welcome', role: 'dialog', 'aria-modal': 'true', 'aria-label': t('ui.welcome.title') }, h('div', { class: 'sb-welcome-bg' }), top, body, dots);
  document.body.append(overlay);

  const steps = [
    () => intro(ctx, overlay, () => go(1)),
    () => languageStep(ctx, choice, () => go(2)),
    () => designStep(ctx, choice, () => go(3)),
    () => scanStep(ctx, choice, finish),
  ];
  const go = async (n) => {
    if (n === 3) {  // the device list may have changed since the page was loaded
      const r = await ctx.conn.request('devices');
      if (r.ok) ctx.devices = r.devices || ctx.devices;
    }
    body.replaceChildren(steps[n]());
    [...dots.children].forEach((d, i) => d.classList.toggle('on', i === n));
    overlay.dataset.step = String(n);
    const focus = body.querySelector('input:checked, .sb-lang[aria-checked="true"], .sb-welcome-btn');
    if (n > 0 && focus) focus.focus({ preventScroll: true });
  };
  const finish = async () => {
    store.set('ui.console_design', choice.design);
    for (const r of choice.plan) if (!store.get(r.key, '')) store.set(r.key, r.device.id);  // never override what the user set
    store.set('ui.welcome_done', true);
    done();
    if (!reduced(store)) {
      overlay.classList.add('is-leaving');
      await wait(650);
    }
    overlay.remove();
  };
  go(0);
}
