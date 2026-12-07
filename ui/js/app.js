// SoundBar interface: connects to the engine, keeps the parameter mirror and renders the pages.
// URL: http://127.0.0.1:<port>/?token=<token>  (the shell passes the token; it is kept for reloads in sessionStorage)

import { Connection } from './conn.js';
import { ParamStore } from './store.js';
import { setCatalog, t } from './i18n.js';
import { h, clear, Scope, icons } from './dom.js';
import { renderConsole, layoutInfo, MeterHub } from './console.js';
import { renderSettings } from './settings.js';
import { renderApps } from './apps.js';
import { renderMacros } from './macros.js';
import { renderEq } from './eq.js';
import { renderAnalyzer } from './analyzer.js';
import { renderSoundboard } from './soundboard.js';
import { hasApp } from './features.js';
import { applyTheme } from './theme.js';
import { enableDrag, windowButtons, host } from './winchrome.js';
import { showWelcome } from './welcome.js';
import { startMedia } from './nowplaying.js';

const params = new URLSearchParams(location.search);
let token = params.get('token');
try {
  if (token) sessionStorage.setItem('sb-token', token);
  else token = sessionStorage.getItem('sb-token') || localStorage.getItem('sb-device-token');
} catch { /* storage unavailable */ }
if (!token && location.pathname === '/') location.replace('/pair.html');

const conn = new Connection(`${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws?token=${encodeURIComponent(token || '')}`);
const store = new ParamStore(conn);
const hub = new MeterHub();
const ctx = { conn, store, hub, counts: { strips: 0, buses: 0 }, devices: [], status: {}, stripChannels: () => 2 };

const root = document.getElementById('app');
const pages = ['console', 'eq', 'analyzer', 'soundboard', 'macros', 'apps', 'settings'];
const pageApp = { analyzer: 'sb.analyzer', soundboard: 'sb.soundboard' };
const visiblePages = () => pages.filter((p) => !pageApp[p] || hasApp(ctx, pageApp[p]));
let page = pages.includes(location.hash.slice(1)) ? location.hash.slice(1) : 'console';
let scope = new Scope();
let rendered = false;

function updateNavigation(nav = root.querySelector('.sb-navs')) {
  nav?.replaceChildren(...visiblePages().map((p) => h('a', { class: 'sb-nav', href: '#' + p, 'aria-current': p === page ? 'page' : null }, pageApp[p] ? t('app.' + pageApp[p]) : t('ui.nav.' + p))));
}

function showUpdateBadge(badge, version) {
  if (!badge) return;
  badge.hidden = !version;
  badge.textContent = version ? `↑ ${version}` : '';
  badge.title = version ? t('ui.update.available', { version }) : '';
}

function header() {
  const nav = h('nav', { class: 'sb-navs', 'aria-label': 'SoundBar' });
  updateNavigation(nav);
  const state = h('span', { class: 'sb-conn sb-mono', role: 'status' });
  const badge = h('a', { class: 'sb-update-badge', href: '#settings', onclick: () => { try { sessionStorage.setItem('sb-settings-tab', 'updates'); } catch { /* storage unavailable */ } } });
  showUpdateBadge(badge, updateLatest);
  scope.add(conn.onState((s) => {
    state.textContent = s === 'open' ? `${ctx.status.sample_rate ?? ''} Hz · ${t('ui.status.engine_running')}` : t(s === 'connecting' ? 'ui.status.connecting' : 'ui.status.disconnected');
    state.dataset.state = s;
  }));
  const top = h('header', { class: 'sb-top' }, h('div', { class: 'sb-brand' }, icons.logo(), h('span', null, 'SoundBar')), nav, badge, state);
  // Inside soundbar.exe the window has no Windows title bar: the top bar moves it and carries the window buttons.
  enableDrag(top);
  const buttons = windowButtons();
  if (buttons) top.append(buttons);
  return top;
}

function footer() {
  const st = ctx.status;
  const master = st.master ? `${st.master.device} · ${st.master.buffer} smp` : '';
  startMedia(ctx);
  return h('footer', { class: 'sb-statusbar' }, h('span', { class: 'sb-mono sb-ellipsis sb-master' }, master));
}

function render() {
  scope.dispose();
  scope = new Scope();
  clear(root);
  let body;
  if (page === 'settings') body = renderSettings(scope, ctx);
  else if (page === 'apps') body = renderApps(scope, ctx, updateNavigation);
  else if (page === 'macros') body = renderMacros(scope, ctx);
  else if (page === 'eq') body = renderEq(scope, ctx);
  else if (page === 'analyzer' && hasApp(ctx, 'sb.analyzer')) body = renderAnalyzer(scope, ctx);
  else if (page === 'soundboard' && hasApp(ctx, 'sb.soundboard')) body = renderSoundboard(scope, ctx);
  else body = renderConsole(scope, ctx);
  root.append(header(), h('main', { class: 'sb-main', id: 'main' }, body), footer());
  rendered = true;
}

async function loadAll() {
  const [status, devices] = await Promise.all([conn.request('status'), conn.request('devices')]);
  ctx.status = status.ok ? status : {};
  ctx.devices = devices.devices || [];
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
  render();
  // First start in the SoundBar window, or with ?welcome in a browser for UI development.
  if (!store.get('ui.welcome_done', false) && (host() || params.has('welcome'))) showWelcome(ctx, () => render());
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
        showUpdateBadge(root.querySelector('.sb-update-badge'), latest);
      }
    }
  } catch { /* offline */ }
  setTimeout(pollUpdate, 60000);
}
setTimeout(pollUpdate, 5000);

// Re-render when the layout or language changes; theme changes apply without re-rendering.
store.watchAll(async (v, key) => {
  if (!rendered) return;
  if (key.startsWith('ui.theme') || key === 'ui.accent' || key === 'ui.scale' || key === 'ui.density' || key === 'ui.console_design') applyTheme(store);
  if (key === 'ui.console_design' && page === 'console') render();
  if (key === 'app.language') {
    const cat = await conn.request('i18n', {});
    if (cat.ok) setCatalog(cat);
    render();
  }
  if (/^(strip|bus)\[\d+\]\.(type|label)$/.test(key)) {
    const info = layoutInfo(store, ctx.counts);
    ctx.strips = info.strips;
    ctx.buses = info.buses;
    if (page === 'console') render();
  }
});

window.addEventListener('sb-rerender', () => render());

window.addEventListener('hashchange', () => {
  const p = location.hash.slice(1);
  if (pages.includes(p) && p !== page) {
    page = p;
    render();
  }
});

conn.onState((s) => {
  if (s === 'open') loadAll();
});

// Programs start and stop all the time: look for new capture sources every few seconds and refresh the lists
// (not while a list is open or a field has the focus).
setInterval(async () => {
  if (!rendered || conn.state !== 'open' || document.hidden || (page !== 'console' && page !== 'settings')) return;
  const r = await conn.request('devices');
  if (!r.ok || !Array.isArray(r.devices)) return;
  const ids = (list) => list.map((d) => d.dir + d.id).sort().join('\n');
  if (ids(r.devices) === ids(ctx.devices)) return;
  if (document.activeElement && /^(SELECT|INPUT|TEXTAREA)$/.test(document.activeElement.tagName)) return;
  ctx.devices = r.devices;
  render();
}, 4000);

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
  conn.connect();
}
