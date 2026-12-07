// App Manager: available packages, installed apps and features built into SoundBar.

import { h } from './dom.js';
import { t, tp } from './i18n.js';
import { setInstalledApps } from './features.js';

const FILTERS = {
  all: 'ui.apps.filter_all', installed: 'ui.state.installed', updates: 'ui.apps.filter_updates',
  available: 'ui.state.available', builtin: 'ui.apps.filter_builtin',
};

const BUILTIN = [['sb.macro-buttons', 'control'], ['sb.device-checker', 'tools'], ['sb.asio-bridge', 'tools'], ['sb.web-remote', 'network'], ['sb.mqtt', 'network'], ['sb.vban-video', 'network']];
const installed = (app) => app.state === 'installed' || app.state === 'update';

function appName(a) {
  const name = t('app.' + a.id);
  return name === a.id.split('.').pop() ? (a.name || a.id) : name;
}
function appSummary(a) {
  const summary = t('app.' + a.id + '.summary');
  return summary === 'summary' ? (a.summary || '') : summary;
}
function stateLabel(a) {
  if (a.busy) return t('ui.state.downloading');
  if (a.state === 'builtin') return t('ui.apps.filter_builtin');
  if (a.state === 'installed') return t(a.enabled ? 'ui.state.installed' : 'ui.state.off');
  if (a.state === 'update') return t('ui.state.update_available');
  if (a.state === 'incompatible') return t('ui.state.incompatible');
  return t('ui.state.available');
}

export function matchesAppFilter(app, filter) {
  if (filter === 'all') return true;
  if (filter === 'installed') return installed(app);
  return app.state === (filter === 'updates' ? 'update' : filter);
}

export function renderApps(scope, ctx, updateNav) {
  const { conn } = ctx;
  let data = { apps: [] };
  let filter = 'all', selected = null, reading = 0, closed = false, timer;
  let catalogWaits = 0;
  const pending = new Map();
  const actionErrors = new Map();
  const list = h('div', { class: 'sb-applist sb-scroll', role: 'list' });
  const detail = h('aside', { class: 'sb-appdetail sb-scroll', 'aria-label': t('ui.apps.tab_overview') });
  const filters = h('div', { class: 'sb-filters', role: 'group', 'aria-label': t('ui.apps.sort_status') });
  const msg = h('div', { class: 'sb-app-status sb-hint', role: 'status' });
  const search = h('input', { class: 'sb-search', type: 'search', placeholder: t('ui.apps.search_placeholder'), 'aria-label': t('ui.action.search') });
  scope.add(() => { closed = true; clearTimeout(timer); });

  const act = async (op, a, extra = {}) => {
    if (pending.has(a.id) || a.busy) return;
    pending.set(a.id, op);
    actionErrors.delete(a.id);
    draw();
    const r = await conn.request(op, { app: a.id, ...extra });
    if (!r.ok) actionErrors.set(a.id, r.error || t('ui.status.disconnected'));
    pending.delete(a.id);
    await load();
  };

  const remove = (a) => {
    if (confirm(t('ui.apps.remove_confirm', { app: appName(a) }))) act('app_remove', a, { keep_settings: false });
  };
  const button = (action, onclick, primary = false) => h('button', { type: 'button',
    class: 'sb-btn' + (primary ? ' sb-primary' : ''), 'data-focus': action, onclick }, t('ui.action.' + action));
  const actions = (a) => {
    if (a.busy || pending.has(a.id)) return [];
    if (a.state === 'available') return [button('install', () => act('app_install', a), true)];
    if (!installed(a)) return [];
    return [
      a.state === 'update' ? button('update', () => act('app_install', a), true) : null,
      button(a.enabled ? 'turn_off' : 'turn_on', () => act('app_enable', a, { enabled: !a.enabled })),
      button('remove', () => remove(a)),
    ];
  };
  const errorFor = (id) => actionErrors.get(id) || (data.errors || []).filter((e) => e.startsWith(id + ': ')).at(-1)?.slice(id.length + 2);
  const viewState = (a) => ({ ...a, busy: a.busy || pending.get(a.id) === 'app_install' });

  const drawDetail = (a) => {
    if (!a) { detail.replaceChildren(); return; }
    const error = errorFor(a.id);
    detail.replaceChildren(...[
      h('div', { class: 'sb-app-detail-head' }, h('h2', { class: 'sb-insp-title' }, appName(a)),
        h('span', { class: 'sb-app-state', role: 'status' }, stateLabel(a))),
      h('p', null, appSummary(a)),
      h('div', { class: 'sb-row-3' }, actions(a)),
      error ? h('p', { class: 'sb-app-status', role: 'status' }, error) : null,
      h('dl', { class: 'sb-facts' },
        h('dt', null, t('ui.apps.publisher')), h('dd', null, a.publisher || 'SoundBar'),
        a.latest || a.installed ? h('dt', null, t('ui.apps.version')) : null,
        a.latest || a.installed ? h('dd', { class: 'sb-mono' }, [a.installed, a.latest !== a.installed && a.latest].filter(Boolean).join(' → ')) : null,
        a.size ? h('dt', null, t('ui.apps.size')) : null,
        a.size ? h('dd', { class: 'sb-mono' }, `${Math.max(1, Math.round(a.size / 1024))} KiB`) : null,
        a.needs ? h('dt', null, t('ui.apps.needs')) : null,
        a.needs ? h('dd', null, `SoundBar ${a.needs}`) : null,
        a.state !== 'builtin' && !a.bundled && data.signed && a.latest ? h('dt', null, t('ui.apps.verification')) : null,
        a.state !== 'builtin' && !a.bundled && data.signed && a.latest ? h('dd', null, t('ui.apps.signed')) : null),
      a.permissions?.length ? h('h3', { class: 'sb-label' }, t('ui.apps.tab_permissions')) : null,
      a.permissions?.length ? h('ul', { class: 'sb-perms' }, a.permissions.map((p) => h('li', null, t('permission.' + p)))) : null,
      a.changelog ? h('h3', { class: 'sb-label' }, t('ui.apps.tab_changes')) : null,
      a.changelog ? h('pre', { class: 'sb-changelog' }, a.changelog) : null,
    ].filter(Boolean));
  };

  const draw = () => {
    const focus = document.activeElement?.dataset.focus;
    filters.replaceChildren(...Object.entries(FILTERS).map(([id, label]) => {
      const n = data.apps.filter((a) => matchesAppFilter(a, id)).length;
      return h('button', { type: 'button', class: 'sb-btn', 'data-focus': id, 'aria-pressed': id === filter ? 'true' : 'false',
        onclick: () => { filter = id; draw(); } }, id === 'updates' ? tp('ui.apps.updates_count', n) : `${t(label)} ${n}`);
    }));
    const q = search.value.trim().toLocaleLowerCase();
    const shown = data.apps.filter((a) => matchesAppFilter(a, filter) &&
      (!q || [appName(a), appSummary(a), t('category.' + a.category), a.id].join(' ').toLocaleLowerCase().includes(q)))
      .sort((a, b) => appName(a).localeCompare(appName(b), document.documentElement.lang));
    const active = shown.find((a) => a.id === selected) || shown[0];
    list.replaceChildren(...shown.map((app) => {
      const a = viewState(app);
      return h('div', { class: 'sb-approw', role: 'listitem' },
        h('button', { type: 'button', class: 'sb-appname', 'data-focus': a.id, 'aria-current': a.id === active?.id ? 'true' : null,
          onclick: () => { selected = a.id; draw(); } },
          h('span', { class: 'sb-app-title' }, appName(a)),
          h('span', { class: 'sb-app-category sb-hint' }, t('category.' + a.category)),
          h('span', { class: 'sb-app-state' }, stateLabel(a)),
          h('span', { class: 'sb-app-summary sb-hint sb-ellipsis', title: appSummary(a) }, appSummary(a))));
    }));
    if (!shown.length) list.append(h('div', { class: 'sb-hint sb-empty' }, t('ui.apps.none')));
    msg.textContent = data.error || data.catalog_error || '';
    drawDetail(active && viewState(active));
    if (focus && !document.activeElement?.dataset.focus) {
      const buttons = [...list.querySelectorAll('button'), ...filters.querySelectorAll('button'), ...detail.querySelectorAll('button')];
      (buttons.find((el) => el.dataset.focus === focus) || list.querySelector('[aria-current="true"]'))?.focus({ preventScroll: true });
    }
  };

  const load = async () => {
    clearTimeout(timer);
    const request = ++reading;
    const r = await conn.request('apps');
    if (closed || reading !== request) return;
    if (r.ok) {
      setInstalledApps(ctx, r.apps);
      updateNav();
      const builtin = BUILTIN.map(([id, category]) => ({ id, category, state: 'builtin', publisher: 'SoundBar' }));
      data = { ...r, apps: [...r.apps.filter((a) => !builtin.some((b) => b.id === a.id)), ...builtin] };
    } else {
      data.error = r.error || t('ui.status.disconnected');
    }
    draw();
    if (data.apps.some((a) => a.busy)) timer = setTimeout(load, 650);
    else if (r.ok && !r.signed && !r.catalog_error && catalogWaits++ < 10) timer = setTimeout(load, 1200);
  };

  search.addEventListener('input', draw);
  const check = button('check_now', async () => {
    check.disabled = true;
    await conn.request('apps_refresh');
    await load();
    check.disabled = false;
  });
  load();
  return h('div', { class: 'sb-apps' },
    h('div', { class: 'sb-apps-top' }, search, filters, check, msg),
    h('div', { class: 'sb-apps-body' }, list, detail));
}
