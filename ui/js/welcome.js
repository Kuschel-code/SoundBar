// First-start setup in the SoundBar window after installation.

import { h, icons } from './dom.js';
import { t, setCatalog } from './i18n.js';
import { enableDrag, windowButtons } from './winchrome.js';
import { suggest } from './analyze.js';
import { deviceLabel } from './devicelabels.js';
import { layoutInfo, stripName, busName } from './console.js';

const LANGUAGES = [['en', 'English'], ['zh-Hans', '简体中文'], ['zh-Hant', '繁體中文'], ['hi', 'हिन्दी'], ['es', 'Español'], ['ar', 'العربية'], ['fr', 'Français'], ['bn', 'বাংলা'], ['pt-BR', 'Português (Brasil)'], ['ru', 'Русский'], ['id', 'Bahasa Indonesia'], ['ur', 'اردو'], ['de', 'Deutsch'], ['ja', '日本語'], ['mr', 'मराठी'], ['vi', 'Tiếng Việt'], ['te', 'తెలుగు'], ['ha', 'Hausa'], ['tr', 'Türkçe'], ['pa', 'ਪੰਜਾਬੀ'], ['sw', 'Kiswahili'], ['fil', 'Filipino'], ['ta', 'தமிழ்'], ['fa', 'فارسی'], ['ko', '한국어'], ['th', 'ไทย'], ['it', 'Italiano'], ['gu', 'ગુજરાતી'], ['pl', 'Polski'], ['uk', 'Українська'], ['nl', 'Nederlands']];

let shown = false;

const reduced = (store) => window.matchMedia('(prefers-reduced-motion: reduce)').matches || store.get('ui.animations', true) === false;
const wait = (ms) => new Promise((r) => setTimeout(r, ms));

// ─── The water button ────────────────────────────────────────────────────────

function dropSvg() {
  return h('svg', { class: 'sb-drop', viewBox: '0 0 24 34', width: 24, height: 34, 'aria-hidden': 'true' },
    h('path', { d: 'M12 1 C12 1 3 14 3 22 a9 9 0 0 0 18 0 C21 14 12 1 12 1 Z', fill: 'currentColor' }),
    h('path', { d: 'M8 21 a4.5 4.5 0 0 0 3.5 4.4', fill: 'none', stroke: 'rgba(255,255,255,.55)', 'stroke-width': 1.6, 'stroke-linecap': 'round' }));
}

function tapSvg() {
  return h('svg', { class: 'sb-tap', viewBox: '0 0 96 52', width: 96, height: 52, 'aria-hidden': 'true' },
    h('path', { d: 'M6 22h45a14 14 0 0 1 14 14v4h21v-4A31 31 0 0 0 55 5H6z', fill: 'var(--raised)', stroke: 'currentColor', 'stroke-width': 2, 'stroke-linejoin': 'round' }),
    h('path', { d: 'M4 3v22M63 40h25M75.5 40v5', fill: 'none', stroke: 'currentColor', 'stroke-width': 3, 'stroke-linecap': 'round' }));
}

// Start the ripples at the button edge and let them reach the corners of the setup screen.
function wave(overlay, button) {
  const r = button.getBoundingClientRect();
  const o = overlay.getBoundingClientRect();
  const cx = r.left + r.width / 2 - o.left;
  const cy = r.top + r.height / 2 - o.top;
  const reach = Math.hypot(Math.max(cx, o.width - cx), Math.max(cy, o.height - cy));
  for (let i = 0; i < 2; i++) {
    const ring = h('div', { class: 'sb-wave', style: { left: cx + 'px', top: cy + 'px', '--to': String((reach * 2.1) / r.width), '--delay': i * 110 + 'ms' } });
    ring.addEventListener('animationend', () => ring.remove(), { once: true });
    overlay.append(ring);
  }
}

function intro(ctx, overlay, next) {
  const { store } = ctx;
  const button = h('button', { type: 'button', class: 'sb-drop-btn' }, t('ui.welcome.begin'));
  const stage = h('div', { class: 'sb-drop-stage' }, tapSvg(), dropSvg(), button);
  button.addEventListener('click', async () => {
    button.disabled = true;
    if (reduced(store)) { next(); return; }
    stage.classList.add('is-falling');
    await wait(360);
    stage.classList.add('is-impact');
    wave(overlay, button);
    await wait(560);
    next();
  });
  const root = h('div', { class: 'sb-welcome-step sb-welcome-intro' },
    h('div', { class: 'sb-welcome-logo' }, icons.logo()),
    h('h1', null, t('ui.welcome.title')),
    stage);
  queueMicrotask(() => button.focus({ preventScroll: true }));
  return root;
}

// ─── Language ────────────────────────────────────────────────────────────────

// Downloads the Language Pack once (the engine falls back to the copy of the installer when offline).
async function installLanguage(ctx, code, say) {
  const { conn, store } = ctx;
  const find = async () => {
    const { apps = [], errors = [] } = await conn.request('apps');
    return { app: apps.find((a) => a.id === 'sb.language-pack'), error: errors.filter((e) => e.startsWith('sb.language-pack: ')).at(-1) };
  };
  const installed = (a) => a && ['installed', 'update'].includes(a.state);
  let { app } = await find();
  if (!installed(app)) {
    say(t('ui.state.downloading'));
    let r = await conn.request('app_install', { app: 'sb.language-pack' });
    if (!r.ok) {
      await conn.request('apps_refresh');
      r = await conn.request('app_install', { app: 'sb.language-pack' });
    }
    if (!r.ok) return r.error || 'error';
    for (let i = 0; i < 100; i++) {
      const state = await find();
      app = state.app;
      if (!app?.busy) {
        if (!installed(app)) return state.error || t('ui.status.disconnected');
        break;
      }
      await wait(800);
    }
    if (!installed(app)) return t('ui.status.disconnected');
  }
  if (app.enabled === false) {
    const r = await conn.request('app_enable', { app: app.id, enabled: true });
    if (!r.ok) return r.error || t('ui.status.disconnected');
  }
  const saved = await store.set('app.language', code);
  if (!saved.ok) return saved.error || t('ui.status.disconnected');
  const cat = await conn.request('i18n', {});
  if (cat.ok) setCatalog(cat);
  return '';
}

function languageStep(ctx, choice, next) {
  const note = h('p', { class: 'sb-welcome-sub', role: 'status' });
  const languages = h('select', { class: 'sb-sel sb-welcome-select', 'aria-label': t('ui.welcome.language_title') },
    LANGUAGES.map(([code, native]) => h('option', { value: code, lang: code, dir: 'auto' }, native)));
  languages.value = choice.language;
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: async () => {
    go.disabled = languages.disabled = true;
    note.textContent = '';
    try {
      choice.language = languages.value;
      if (choice.language !== 'en') {
        const error = await installLanguage(ctx, choice.language, (m) => { note.textContent = m; });
        if (error) { note.textContent = error; return; }
      } else {
        const saved = await ctx.store.set('app.language', 'en');
        if (!saved.ok) { note.textContent = saved.error || t('ui.status.disconnected'); return; }
        const cat = await ctx.conn.request('i18n', {});
        if (cat.ok) setCatalog(cat);
      }
      next();
    } finally {
      go.disabled = languages.disabled = false;
    }
  } }, t('ui.welcome.next'));
  return h('div', { class: 'sb-welcome-step' }, h('h2', null, t('ui.welcome.language_title')), languages, note, go);
}

const p = (text) => h('p', { class: 'sb-welcome-sub' }, text);

// ─── "Looking at this PC": which connector has what ──────────────────────────

// Default choices for the available hardware connectors. Preserve any saved assignments.
export function planDevices(ctx) {
  const { store, devices } = ctx;
  const found = suggest(devices);
  const { strips, buses } = layoutInfo(store, ctx.counts);
  const hwBuses = buses.filter((b) => b.type !== 'virtual');
  const hwStrip = strips.find((s) => !s.virtual);
  const plan = [];
  const add = (key, label, suggestion, devices) => {
    const saved = store.get(key, '');
    const current = saved && ctx.devices.find((d) => d.id === saved);
    const options = saved && !devices.some((d) => d.id === saved) ? [...devices, current || { id: saved, name: saved }] : devices;
    plan.push({ key, label, options, value: saved || suggestion?.id || '' });
  };
  if (hwBuses[0]) add(`bus[${hwBuses[0].index}].out.device`, busName(store, hwBuses[0]), found.a1, found.outputs);
  if (hwBuses[1]) add(`bus[${hwBuses[1].index}].out.device`, busName(store, hwBuses[1]), found.a2, found.outputs);
  if (hwStrip) add(`strip[${hwStrip.index}].in.device`, stripName(store, hwStrip), found.mic, found.inputs);
  return plan;
}

function scanStep(ctx, choice, finish) {
  const plan = planDevices(ctx);
  const fields = plan.map((r) => {
    const select = h('select', { class: 'sb-sel sb-welcome-select' },
      h('option', { value: '' }, t(r.key === 'bus[0].out.device' ? 'ui.console.default_device' : 'ui.console.no_device')),
      r.options.map((d) => h('option', { value: d.id }, deviceLabel(d))));
    select.value = r.value;
    select.addEventListener('change', () => { r.value = select.value; });
    return select;
  });
  const [a1, a2] = plan.filter((r) => r.key.startsWith('bus['));
  if (a1 && a2) {
    const [main, secondary] = fields;
    const sync = (changed) => {
      if (changed && a1.value && a2.value === a1.value) secondary.value = a2.value = '';
      for (const opt of secondary.options) opt.disabled = !!opt.value && opt.value === a1.value && opt.value !== a2.value;
    };
    main.addEventListener('change', () => sync(true));
    secondary.addEventListener('change', () => sync(false));
    sync(false);
  }
  const rows = plan.map((r, i) => h('label', { class: 'sb-scan-row' }, h('span', { class: 'sb-scan-to' }, r.label), fields[i]));
  choice.plan = plan;
  const note = h('p', { class: 'sb-welcome-sub', role: 'status' });
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: async () => {
    go.disabled = true;
    for (const field of fields) field.disabled = true;
    note.textContent = await finish();
    go.disabled = false;
    for (const field of fields) field.disabled = false;
  } }, t('ui.welcome.finish'));
  return h('div', { class: 'sb-welcome-step' },
    h('h2', null, t('ui.welcome.scan_title')),
    h('div', { class: 'sb-scan' }, rows),
    p(t('ui.welcome.scan_hint')), note, go);
}

// ─── Entry ───────────────────────────────────────────────────────────────────

export function showWelcome(ctx, done) {
  if (shown) return;
  shown = true;
  const { store } = ctx;
  const system = (navigator.language || 'en').toLowerCase();
  const guess = LANGUAGES.find(([c]) => c.toLowerCase() === system) || LANGUAGES.find(([c]) => c.toLowerCase() === system.split('-')[0]) || LANGUAGES[0];
  const choice = { language: guess[0], plan: [] };
  const body = h('div', { class: 'sb-welcome-body' });
  const top = h('div', { class: 'sb-welcome-top' });
  enableDrag(top);
  const buttons = windowButtons();
  if (buttons) top.append(buttons);
  const ripples = h('div', { class: 'sb-welcome-ripples', 'aria-hidden': 'true' });
  const overlay = h('div', { class: 'sb-welcome', role: 'dialog', 'aria-modal': 'true', 'aria-label': t('ui.welcome.title') }, top, body, ripples);
  const root = document.querySelector('.sb-root');
  if (root) root.inert = true;
  if (reduced(store)) overlay.classList.add('is-static');
  document.body.append(overlay);

  const steps = [
    () => intro(ctx, ripples, () => go(1)),
    () => languageStep(ctx, choice, () => go(2)),
    () => scanStep(ctx, choice, finish),
  ];
  const go = async (n) => {
    if (n === 2) {  // the device list may have changed since the page was loaded
      const r = await ctx.conn.request('devices');
      if (r.ok) ctx.devices = r.devices || ctx.devices;
    }
    body.replaceChildren(steps[n]());
    overlay.setAttribute('aria-label', body.querySelector('h1, h2').textContent);
    overlay.dataset.step = String(n);
    const focus = body.querySelector('select, .sb-welcome-btn');
    if (n > 0 && focus) focus.focus({ preventScroll: true });
  };
  const finish = async () => {
    for (const r of choice.plan) {
      const previous = store.get(r.key, '');
      if (previous === r.value) continue;
      const result = await store.set(r.key, r.value);
      if (!result.ok) {
        store.apply(r.key, previous);
        return result.error || t('ui.status.disconnected');
      }
    }
    const result = await store.set('ui.welcome_done', true);
    if (!result.ok) {
      store.apply('ui.welcome_done', false);
      return result.error || t('ui.status.disconnected');
    }
    done();
    if (!reduced(store)) {
      overlay.classList.add('is-leaving');
      await wait(240);
    }
    overlay.remove();
    if (root) root.inert = false;
    document.querySelector('.sb-nav[aria-current="page"]')?.focus();
    return '';
  };
  go(0);
}
