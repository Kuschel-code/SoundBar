// First-start setup in the SoundBar window after installation.

import { h } from './dom.js';
import { t, setCatalog } from './i18n.js';
import { enableDrag, windowButtons } from './winchrome.js';
import { suggest } from './analyze.js';
import { deviceLabel } from './devicelabels.js';
import { layoutInfo, stripName, busName } from './console.js';
import { motionEnabled, reveal } from './motion.js';


let shown = false;

const wait = (ms) => new Promise((r) => setTimeout(r, ms));

export function preferredLanguage(languages, preferences) {
  for (const tag of preferences.filter(Boolean)) {
    try {
      const locale = new Intl.Locale(tag);
      const exact = languages.find(({ code }) => code.toLowerCase() === tag.toLowerCase());
      if (exact) return exact.code;
      if (locale.language === 'zh') {
        const script = languages.find(({ code }) => code === `zh-${locale.maximize().script}`);
        if (script) return script.code;
      }
      const primary = locale.language === 'tl' ? 'fil' : locale.language;
      const compatible = languages.find(({ code }) => code.split('-')[0] === primary);
      if (compatible) return compatible.code;
    } catch { /* Invalid locale reported by the host. */ }
  }
  return 'en';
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

function languageStep(ctx, choice, languages, next) {
  const note = h('p', { class: 'sb-welcome-sub', role: 'status' });
  const select = h('select', { class: 'sb-sel sb-welcome-select', 'aria-label': t('ui.welcome.language_title') },
    languages.map(({ code, native }) => h('option', { value: code, lang: code, dir: 'auto' }, native)));
  select.value = choice.language;
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: async () => {
    go.disabled = select.disabled = true;
    note.textContent = '';
    try {
      choice.language = select.value;
      if (choice.language !== 'en') {
        const error = await installLanguage(ctx, choice.language, (m) => { note.textContent = m; });
        if (error) { note.textContent = error; return; }
      } else {
        const saved = await ctx.store.set('app.language', 'en');
        if (!saved.ok) { note.textContent = saved.error || t('ui.status.disconnected'); return; }
        const cat = await ctx.conn.request('i18n', {});
        if (cat.ok) setCatalog(cat);
      }
      await next();
    } finally {
      go.disabled = select.disabled = false;
    }
  } }, t('ui.welcome.next'));
  return h('div', { class: 'sb-welcome-step' }, h('h2', null, t('ui.welcome.language_title')), select, note, go);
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

export function showWelcome(ctx, languages, done) {
  if (shown) return;
  shown = true;
  const { store } = ctx;
  const choice = { language: preferredLanguage(languages, navigator.languages || [navigator.language]), plan: [] };
  const body = h('div', { class: 'sb-welcome-body' });
  const top = h('div', { class: 'sb-welcome-top' });
  enableDrag(top);
  const buttons = windowButtons();
  if (buttons) top.append(buttons);
  const overlay = h('div', { class: 'sb-welcome', role: 'dialog', 'aria-modal': 'true', 'aria-label': t('ui.welcome.language_title') }, top, body);
  const root = document.querySelector('.sb-root');
  if (root) root.inert = true;
  document.body.append(overlay);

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
    if (motionEnabled()) {
      overlay.classList.add('is-leaving');
      await wait(240);
    }
    overlay.remove();
    if (root) root.inert = false;
    document.querySelector('.sb-nav[aria-current="page"]')?.focus();
    return '';
  };

  const show = (step) => {
    const switching = body.childElementCount > 0;
    body.replaceChildren(step);
    overlay.setAttribute('aria-label', step.querySelector('h2').textContent);
    step.querySelector('select, .sb-welcome-btn')?.focus({ preventScroll: true });
    if (switching) reveal(step);
  };
  show(languageStep(ctx, choice, languages, async () => {
    // Audio devices may have changed while the user was selecting a language.
    const r = await ctx.conn.request('devices');
    if (r.ok && Array.isArray(r.devices)) ctx.devices.splice(0, ctx.devices.length, ...r.devices);
    show(scanStep(ctx, choice, finish));
  }));
}
