// SoundBar interface: connects to the engine, keeps the parameter mirror and renders the pages.
// URL: http://127.0.0.1:<port>/?token=<token>  (the shell passes the token; it is kept for reloads in sessionStorage)

import { Connection } from './conn.js';
import { ParamStore } from './store.js';
import { setCatalog, t } from './i18n.js';
import { h, Scope, icons } from './dom.js';
import { renderConsole, layoutInfo, MeterHub, busName } from './console.js';
import { renderSettings } from './settings.js';
import { renderApps } from './apps.js';
import { renderMacros } from './macros.js';
import { renderEq } from './eq.js';
import { renderAnalyzer } from './analyzer.js';
import { renderSoundboard } from './soundboard.js';
import { hasApp } from './features.js';
import { applyTheme } from './theme.js';
import { enableDrag, windowButtons, host, nativeHost } from './winchrome.js';
import { showWelcome } from './welcome.js';
import { startMedia } from './nowplaying.js';
import { reveal } from './motion.js';
import { renderMatrix } from './matrix.js';
import { referenceData, renderReference } from './reference.js';

const params = new URLSearchParams(location.search);
const desktop = params.has('desktop');
let token = params.get('token');
try {
  if (token) {
    sessionStorage.setItem('sb-token', token);
    if (desktop) {
      params.delete('token');
      history.replaceState(null, '', `${location.pathname}?${params}${location.hash}`);
    }
  }
  else token = sessionStorage.getItem('sb-token') || localStorage.getItem('sb-device-token');
} catch { /* storage unavailable */ }
if (!token && location.pathname === '/') location.replace('/pair.html');

const conn = new Connection(`${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws?token=${encodeURIComponent(token || '')}`);
const store = new ParamStore(conn);
const hub = new MeterHub();
const deviceListeners = new Set();
const ctx = { conn, store, hub, counts: { strips: 0, buses: 0 }, devices: [], status: {}, stripChannels: () => 2,
  console: {}, refreshLayout: loadAll, appView: {}, referenceView: {}, eqView: {}, matrixView: {}, deviceNames: new Map(), reloadLanguage, onDevices: (listener) => {
    deviceListeners.add(listener);
    return () => deviceListeners.delete(listener);
  } };

const root = document.getElementById('app');
const local = ['localhost', '127.0.0.1', '[::1]'].includes(location.hostname);
const pages = ['console', 'eq', 'dj', 'matrix', 'analyzer', 'soundboard', 'macros', 'apps', 'reference', 'settings'];
const pageApp = { dj: 'sb.dj', analyzer: 'sb.analyzer', soundboard: 'sb.soundboard' };
const visiblePages = () => pages.filter((p) => (!pageApp[p] || hasApp(ctx, pageApp[p])) && (p !== 'dj' || local));
let page = pages.includes(location.hash.slice(1)) ? location.hash.slice(1) : 'console';
let scope = new Scope();
let renderedPage;
const scrollPositions = new Map();
const focusPositions = new Map();
const focusControls = () => [...main.querySelectorAll('button, input, select, textarea, a[href], [tabindex="0"]')];
const scrollPanes = () => main.querySelectorAll('.sb-scroll, .sb-design-tracks, .sb-tracklist');
const nav = h('nav', { class: 'sb-navs', 'aria-label': 'SoundBar' });
const indicator = h('span', { class: 'sb-nav-indicator', 'aria-hidden': 'true', hidden: true });
const state = h('span', { class: 'sb-conn sb-mono', role: 'status' });
const badge = h('a', { class: 'sb-update-badge', href: '#settings', onclick: () => { try { sessionStorage.setItem('sb-settings-tab', 'updates'); } catch { /* storage unavailable */ } } });
const main = h('main', { class: 'sb-main', id: 'main', tabindex: -1 });
const master = h('span', { class: 'sb-mono sb-ellipsis sb-master' });
const top = h('header', { class: 'sb-top' }, h('div', { class: 'sb-brand' }, icons.logo(), h('span', null, 'SoundBar')), nav, badge, state);
main.addEventListener('focusin', (event) => {
  const controls = focusControls();
  const index = controls.indexOf(event.target);
  if (renderedPage && index >= 0) {
    const node = controls[index];
    focusPositions.set(renderedPage, { index, id: node.getAttribute('data-focus') || node.id || '',
      label: node.getAttribute('aria-label') || '', tag: node.tagName });
  }
});
enableDrag(top);
nav.append(indicator);
let chromeLanguage;
let chromeButtons;

function moveIndicator() {
  const active = nav.querySelector('[aria-current="page"]');
  indicator.hidden = !active;
  if (!active) return;
  indicator.style.width = `${active.offsetWidth}px`;
  indicator.style.translate = `${active.offsetLeft}px ${active.offsetTop + active.offsetHeight - 2}px`;
}
new ResizeObserver(moveIndicator).observe(nav);

function updateNavigation() {
  const links = new Map([...nav.querySelectorAll('a')].map((link) => [link.hash.slice(1), link]));
  let next = indicator.nextSibling;
  for (const p of visiblePages()) {
    const link = links.get(p) || h('a', { class: 'sb-nav', href: '#' + p });
    links.delete(p);
    const label = p === 'dj' ? 'DJ' : pageApp[p] ? t('app.' + pageApp[p]) : t('ui.nav.' + p);
    if (link.textContent !== label) link.textContent = label;
    if (p === page) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
    if (link !== next) nav.insertBefore(link, next);
    next = link.nextSibling;
  }
  for (const link of links.values()) link.remove();
  moveIndicator();
}

function showUpdateBadge(version) {
  badge.hidden = !version;
  badge.textContent = version ? `↑ ${version}` : '';
  badge.title = version ? t('ui.update.available', { version }) : '';
}

function showConnection(s = conn.state) {
  const engine = t('ui.status.engine_running');
  const label = s === 'open' ? (ctx.status.sample_rate ? `${ctx.status.sample_rate} Hz · ${engine}` : engine)
    : t(s === 'connecting' ? 'ui.status.connecting' : 'ui.status.disconnected');
  if (state.textContent !== label) state.textContent = label;
  state.dataset.state = s;
}

function showMaster() {
  const device = ctx.status.master;
  const label = device ? `${device.device} · ${device.buffer} smp` : '';
  if (master.textContent !== label) master.textContent = label;
}

function updateChrome() {
  updateNavigation();
  showUpdateBadge(updateLatest);
  showConnection();
  showMaster();
  const language = document.documentElement.lang;
  if (language === chromeLanguage) return;
  chromeLanguage = language;
  chromeButtons?.remove();
  chromeButtons = windowButtons();
  if (!chromeButtons && desktop && !nativeHost()) {
    const close = t('ui.action.close');
    chromeButtons = h('button', { type: 'button', class: 'sb-winbtn sb-winclose', title: close, 'aria-label': close,
      onclick: async () => {
        if (!window.confirm(`${close} SoundBar?`)) return;
        const reply = await conn.request('command', { name: 'shutdown' });
        if (reply.ok) { conn.close(); conn.setState('closed'); }
      } }, icons.close());
  }
  if (chromeButtons) top.append(chromeButtons);
}

function render() {
  const first = !renderedPage;
  const changed = !first && page !== renderedPage;
  const focusInPage = main.contains(document.activeElement);
  if (renderedPage) scrollPositions.set(renderedPage, [...scrollPanes()].map((pane) => [pane.scrollLeft, pane.scrollTop]));
  scope.dispose();
  scope = new Scope();
  let body;
  if (page === 'settings') body = renderSettings(scope, ctx);
  else if (page === 'apps') body = renderApps(scope, ctx, updateNavigation);
  else if (page === 'reference') body = renderReference(scope, ctx);
  else if (page === 'macros') body = renderMacros(scope, ctx);
  else if (page === 'eq') body = renderEq(scope, ctx);
  else if (page === 'matrix') body = renderMatrix(scope, ctx);
  else if (page === 'dj' && local && hasApp(ctx, 'sb.dj')) body = djPage(scope);
  else if (page === 'analyzer' && hasApp(ctx, 'sb.analyzer')) body = renderAnalyzer(scope, ctx);
  else if (page === 'soundboard' && hasApp(ctx, 'sb.soundboard')) body = renderSoundboard(scope, ctx);
  else body = renderConsole(scope, ctx);
  if (first) startMedia(ctx);
  main.replaceChildren(body);
  scrollPanes().forEach((pane, i) => { if (scrollPositions.get(page)?.[i]) pane.scrollTo(...scrollPositions.get(page)[i]); });
  renderedPage = page;
  updateChrome();
  const saved = focusPositions.get(page);
  if ((focusInPage || (changed && saved)) && !root.inert) {
    const controls = focusControls();
    const exact = saved?.id && controls.find((el) => (el.getAttribute('data-focus') || el.id) === saved.id);
    const atIndex = saved && controls[saved.index];
    const equivalent = atIndex?.tagName === saved?.tag && (atIndex?.getAttribute('aria-label') || '') === saved?.label ? atIndex : null;
    (exact || equivalent || main).focus({ preventScroll: true });
  }
  if (changed) reveal(body);
}

function djPage(scope) {
  const view = h('div', { class: 'sb-dj-host sb-scroll', 'aria-busy': 'true' });
  let closed = false;
  scope.add(() => { closed = true; });
  const token = new URL(conn.url).searchParams.get('token') || '';
  const revision = new URLSearchParams({ token, version: ctx.appView.djVersion || '' });
  import('/dj-addon.js?' + revision).then(({ mount }) => {
    if (closed) return;
    const outputs = layoutInfo(store, ctx.counts).buses.filter((bus) => !bus.removed)
      .map((bus) => ({ index: bus.index, label: busName(store, bus) }));
    scope.add(mount(view, { h, t, outputs, request: (params) => conn.request('dj', params) }));
    view.removeAttribute('aria-busy');
  }).catch(() => {
    if (closed) return;
    view.removeAttribute('aria-busy');
    view.textContent = t('ui.dj.app_required');
  });
  return view;
}

let layoutRequest;
function loadAll() {
  if (!layoutRequest) layoutRequest = loadCurrentLayout().finally(() => { layoutRequest = null; });
  return layoutRequest;
}

async function loadCurrentLayout() {
  const devices = conn.request('devices').then(updateDevices);
  const status = await conn.request('status');
  if (!status.ok) return;
  ctx.status = status;
  ctx.counts = { strips: status.strips || 0, buses: status.buses || 0 };
  const patterns = ['strip[*]', 'bus[*]', 'ui', 'app.language', 'engine.sr', 'engine.sr_source', 'recorder', 'remote', 'fx', 'vban', 'midi', 'macro', 'volkeys'];
  const eqKeys = [];
  for (let s = 0; s < ctx.counts.strips; s++) eqKeys.push(`strip[${s}].eq.ch[0].cell[*]`);
  await store.load([...patterns, ...eqKeys]);
  await store.subscribe(patterns);
  const cat = await conn.request('i18n', {});
  if (cat.ok) setCatalog(cat);
  ctx.stripChannels = (s) => Number(store.get(`strip[${s}].in.channels`, 2)) || 2;
  const info = layoutInfo(store, ctx.counts);
  ctx.strips = info.strips;
  ctx.buses = info.buses;
  applyTheme(store);
  const setup = !store.get('ui.welcome_done', false) && (host() || params.has('welcome'));
  render();
  if (!setup) return;
  await devices;
  const languages = await referenceData().then((data) => data.languages).catch(() => [{ code: 'en', native: 'English' }]);
  showWelcome(ctx, languages, () => render());
}

// A small badge in the top bar when a newer SoundBar exists (looked up by the engine every few hours).
let updateLatest = '';
async function pollUpdate() {
  try {
    if (conn.state === 'open') {
      const s = await conn.request('update', { action: 'status' });
      const latest = s.ok && s.available ? s.latest : '';
      if (latest !== updateLatest) {
        updateLatest = latest;
        showUpdateBadge(latest);
      }
    }
  } catch { /* offline */ }
  setTimeout(pollUpdate, 60000);
}
setTimeout(pollUpdate, 5000);

let languageRequest = 0;
async function reloadLanguage() {
  const request = ++languageRequest;
  const cat = await conn.request('i18n', {});
  if (!cat.ok || request !== languageRequest) return;
  setCatalog(cat);
  render();
}

// Re-render when the layout or language changes; theme changes apply without re-rendering.
store.watchAll((v, key) => {
  if (!renderedPage) return;
  if (['ui.theme', 'ui.accent', 'ui.scale', 'ui.density', 'ui.console_design', 'ui.animations'].includes(key)) applyTheme(store);
  if (key === 'ui.console_design' && page === 'console') render();
  if (key === 'app.language') reloadLanguage();
  if (/^(strip|bus)\[\d+\]\.(type|label|removed|in\.source)$/.test(key)) {
    const info = layoutInfo(store, ctx.counts);
    ctx.strips = info.strips;
    ctx.buses = info.buses;
    if ((page === 'console' && !ctx.console.adding) || page === 'matrix') render();
  }
});

window.addEventListener('sb-rerender', () => render());

window.addEventListener('hashchange', () => {
  const p = location.hash.slice(1);
  if (pages.includes(p) && p !== page) {
    page = p;
    if (renderedPage) render();
  }
});
window.addEventListener('keydown', (event) => {
  if (!(event.metaKey || event.ctrlKey) || event.altKey || event.shiftKey) return;
  const key = Number(event.key);
  const target = Number.isInteger(key) && visiblePages()[key - 1];
  if (!target || !nativeHost()) return;
  event.preventDefault();
  location.hash = target;
});

conn.onState((s) => {
  showConnection(s);
  if (s === 'open') loadAll();
});

// Device changes update the mounted controls without rebuilding the active page.
let checkingDevices = false;
function updateDevices(reply) {
  if (!reply.ok || !Array.isArray(reply.devices)) return;
  if (renderedPage && !ctx.console.adding && reply.strips && reply.buses && (ctx.counts.strips !== reply.strips || ctx.counts.buses !== reply.buses))
    loadAll();
  const pathsChanged = reply.audio_paths && JSON.stringify(reply.audio_paths) !== JSON.stringify(ctx.status.audio_paths);
  const rateChanged = reply.sample_rate && reply.sample_rate !== ctx.status.sample_rate;
  if (pathsChanged) ctx.status.audio_paths = reply.audio_paths;
  if ('master' in reply) {
    ctx.status.master = reply.master;
    ctx.status.sample_rate = reply.sample_rate;
    showMaster();
    showConnection();
  }
  const devicesChanged = JSON.stringify(reply.devices) !== JSON.stringify(ctx.devices);
  if (!devicesChanged && !pathsChanged && !rateChanged) return;
  if (devicesChanged) ctx.devices.splice(0, ctx.devices.length, ...reply.devices);
  for (const device of ctx.devices) ctx.deviceNames.set(`${device.dir}:${device.id}`, device.name);
  for (const listener of deviceListeners) listener();
}
setInterval(async () => {
  if (checkingDevices || !renderedPage || conn.state !== 'open' || document.hidden || (page !== 'console' && page !== 'settings')) return;
  checkingDevices = true;
  try {
    updateDevices(await conn.request('devices'));
  } finally {
    checkingDevices = false;
  }
}, 1800);

// Meters at about 30 frames/s while the console is visible.
let polling = false;
async function poll() {
  if (!polling && conn.state === 'open' && page === 'console' && !document.hidden) {
    polling = true;
    const m = await conn.request('meters');
    polling = false;
    if (m.ok) hub.update(m);
  }
  setTimeout(() => requestAnimationFrame(poll), 33);
}
poll();

if (!token) {
  root.replaceChildren(h('div', { class: 'sb-empty' }, 'SoundBar: open this page through the SoundBar window or with ?token=… from control.json.'));
} else {
  root.replaceChildren(top, main, h('footer', { class: 'sb-statusbar' }, master));
  updateChrome();
  conn.connect();
}
