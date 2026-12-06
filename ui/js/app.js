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
import { applyTheme } from './theme.js';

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
const pages = ['console', 'macros', 'apps', 'settings'];
let page = pages.includes(location.hash.slice(1)) ? location.hash.slice(1) : 'console';
let scope = new Scope();
let lastChange = '';
let rendered = false;

function header() {
  const nav = h('nav', { class: 'sb-navs', 'aria-label': 'SoundBar' },
    pages.map((p) => h('a', { class: 'sb-nav', href: '#' + p, 'aria-current': p === page ? 'page' : null }, t('ui.nav.' + p))));
  const state = h('span', { class: 'sb-conn sb-mono', role: 'status' });
  scope.add(conn.onState((s) => {
    state.textContent = s === 'open' ? `${ctx.status.sample_rate ?? ''} Hz · ${t('ui.status.engine_running')}` : t(s === 'connecting' ? 'ui.status.connecting' : 'ui.status.disconnected');
    state.dataset.state = s;
  }));
  const top = h('header', { class: 'sb-top' }, h('div', { class: 'sb-brand' }, icons.logo(), h('span', null, 'SoundBar')), nav, state);
  // Inside soundbar.exe the window has no Windows title bar: the top bar moves it and carries the window buttons.
  const host = window.chrome?.webview;
  if (host) {
    top.addEventListener('mousedown', (e) => {
      if (e.button === 0 && !e.target.closest('a, button, input, select, textarea')) { e.preventDefault(); host.postMessage('drag'); }
    });
    top.append(h('div', { class: 'sb-winbtns' },
      h('button', { type: 'button', class: 'sb-winbtn', title: t('ui.action.minimize'), 'aria-label': t('ui.action.minimize'), onclick: () => host.postMessage('minimize') }, icons.minimize()),
      h('button', { type: 'button', class: 'sb-winbtn sb-winclose', title: t('ui.action.close'), 'aria-label': t('ui.action.close'), onclick: () => host.postMessage('close') }, icons.close())));
  }
  return top;
}

function footer() {
  const last = h('span', { class: 'sb-ellipsis' }, lastChange ? t('ui.status.last_change', { what: lastChange }) : '');
  scope.add(store.watchAll((v, key) => {
    if (key.startsWith('ui.')) return;
    lastChange = key + ' = ' + JSON.stringify(v);
    last.textContent = t('ui.status.last_change', { what: lastChange });
  }));
  const st = ctx.status;
  const master = st.master ? `${st.master.device} · ${st.master.buffer} smp` : '';
  return h('footer', { class: 'sb-statusbar sb-mono' }, h('span', null, master), last);
}

function render() {
  scope.dispose();
  scope = new Scope();
  clear(root);
  let body;
  if (page === 'settings') body = renderSettings(scope, ctx);
  else if (page === 'apps') body = renderApps(scope, ctx);
  else if (page === 'macros') body = renderMacros(scope, ctx);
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
}

// Re-render when the layout or language changes; theme changes apply without re-rendering.
store.watchAll(async (v, key) => {
  if (!rendered) return;
  if (key.startsWith('ui.theme') || key === 'ui.accent' || key === 'ui.scale' || key === 'ui.density') applyTheme(store);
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
