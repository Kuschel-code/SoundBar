// App Manager: available packages, installed apps and features built into SoundBar.

import { h } from './dom.js';
import { t, tp } from './i18n.js';
import { setInstalledApps } from './features.js';
import { referenceData } from './reference.js';
import { reveal } from './motion.js';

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
  const { conn, appView } = ctx;
  let data = { apps: [] };
  let reading = 0, closed = false, timer, restored = false;
  let detailId, detailState;
  let catalogWaits = 0;
  let appFeatures = new Map();  // app id → feature ids (from the generated reference data)
  referenceData().then(({ entries }) => {
    appFeatures = new Map(entries.filter((e) => e.kind === 'app').map((e) => [e.id, e.features || []]));
    detailState = undefined;
    if (!closed) draw();
  }).catch(() => {});
  const pending = appView.pending ??= new Map();
  const actionErrors = appView.actionErrors ??= new Map();
  const list = h('div', { class: 'sb-applist sb-scroll', role: 'list' });
  const empty = h('div', { class: 'sb-hint sb-empty' }, t('ui.apps.none'));
  const rows = new Map();
  const content = h('div');
  const detail = h('aside', { class: 'sb-appdetail sb-scroll', 'aria-label': t('ui.apps.tab_overview') }, content);
  const filters = h('div', { class: 'sb-filters', role: 'group', 'aria-label': t('ui.apps.sort_status') });
  const msg = h('div', { class: 'sb-app-status sb-hint', role: 'status' });
  const search = h('input', { class: 'sb-search', type: 'search', placeholder: t('ui.apps.search_placeholder'), 'aria-label': t('ui.action.search') });
  search.value = appView.query || '';
  scope.add(() => { closed = true; clearTimeout(timer); appView.scrollTop = list.scrollTop; });

  const act = async (op, a, extra = {}) => {
    if (pending.has(a.id) || a.busy) return;
    pending.set(a.id, op);
    actionErrors.delete(a.id);
    draw();
    const r = await conn.request(op, { app: a.id, ...extra });
    if (!r.ok) actionErrors.set(a.id, r.error || t('ui.status.disconnected'));
    pending.delete(a.id);
    if (!closed) await load();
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
    if (!a) { detailId = detailState = undefined; content.replaceChildren(); return; }
    const error = errorFor(a.id);
    const features = appFeatures.get(a.id) || [];
    const tabs = [['overview', t('ui.apps.tab_overview')],
      features.length ? ['features', t('ui.apps.tab_features')] : null,
      a.permissions?.length ? ['permissions', t('ui.apps.tab_permissions')] : null,
      a.changelog ? ['changes', t('ui.apps.tab_changes')] : null].filter(Boolean);
    const tab = tabs.some(([id]) => id === appView.detailTab) ? appView.detailTab : 'overview';
    const snapshot = JSON.stringify([a, error, pending.get(a.id), data.signed, tab, features]);
    if (snapshot === detailState) return;
    const changed = detailId !== a.id;
    const top = detail.scrollTop;
    detailId = a.id;
    detailState = snapshot;
    content.replaceChildren(...[
      h('div', { class: 'sb-app-detail-head' }, h('span', { class: 'sb-app-icon big', 'aria-hidden': 'true' }, [...appName(a)][0]?.toUpperCase() || ''),
        h('h2', { class: 'sb-insp-title' }, appName(a)),
        h('span', { class: 'sb-app-state', role: 'status' }, stateLabel(a))),
      h('div', { class: 'sb-row-3 sb-app-actions' }, actions(a)),
      error ? h('p', { class: 'sb-app-status', role: 'status' }, error) : null,
      tabs.length > 1 ? h('div', { class: 'sb-apptabs', role: 'tablist', 'aria-label': t('ui.apps.tab_overview') },
        tabs.map(([id, label]) => h('button', { type: 'button', class: 'sb-apptab', role: 'tab', 'aria-selected': String(id === tab), 'data-tab': id,
          onclick: () => { appView.detailTab = id; detailState = undefined; draw(); } }, label))) : null,
      tab === 'overview' ? h('p', null, appSummary(a)) : null,
      tab === 'overview' ? h('dl', { class: 'sb-facts' },
        h('dt', null, t('ui.apps.publisher')), h('dd', null, a.publisher || 'SoundBar'),
        a.latest || a.installed ? h('dt', null, t('ui.apps.version')) : null,
        a.latest || a.installed ? h('dd', { class: 'sb-mono' }, [a.installed, a.latest !== a.installed && a.latest].filter(Boolean).join(' → ')) : null,
        a.size ? h('dt', null, t('ui.apps.size')) : null,
        a.size ? h('dd', { class: 'sb-mono' }, `${Math.max(1, Math.round(a.size / 1024))} KiB`) : null,
        a.needs ? h('dt', null, t('ui.apps.needs')) : null,
        a.needs ? h('dd', null, `SoundBar ${a.needs}`) : null,
        a.state !== 'builtin' && !a.bundled && data.signed && a.latest ? h('dt', null, t('ui.apps.verification')) : null,
        a.state !== 'builtin' && !a.bundled && data.signed && a.latest ? h('dd', null, t('ui.apps.signed')) : null) : null,
      tab === 'features' ? h('ul', { class: 'sb-appfeats' }, features.map((id) =>
        h('li', null, h('strong', null, t('feature.' + id)), h('span', { class: 'sb-hint' }, t(`feature.${id}.desc`))))) : null,
      tab === 'permissions' ? h('ul', { class: 'sb-perms' }, a.permissions.map((p) => h('li', null, t('permission.' + p)))) : null,
      tab === 'changes' ? h('pre', { class: 'sb-changelog' }, a.changelog) : null,
    ].filter(Boolean));
    detail.scrollTop = changed ? 0 : top;
    if (changed) reveal(content);
  };

  const filterButtons = Object.entries(FILTERS).map(([id, label]) => ({ id, label,
    el: h('button', { type: 'button', class: 'sb-btn', 'data-focus': id,
      onclick: () => { appView.filter = id; list.scrollTop = 0; draw(); } }),
  }));
  filters.append(...filterButtons.map(({ el }) => el));

  const appRow = (a, current) => {
    let row = rows.get(a.id);
    if (!row) {
      const title = h('span', { class: 'sb-app-title' });
      const category = h('span', { class: 'sb-app-category sb-hint' });
      const state = h('span', { class: 'sb-app-state' });
      const summary = h('span', { class: 'sb-app-summary sb-hint sb-ellipsis' });
      const icon = h('span', { class: 'sb-app-icon', 'aria-hidden': 'true' });
      const select = h('button', { type: 'button', class: 'sb-appname', 'data-focus': a.id,
        onclick: () => { appView.selected = a.id; draw(); } }, icon, title, category, state, summary);
      row = { title, category, state, summary, select, icon, el: h('div', { class: 'sb-approw', role: 'listitem' }, select) };
      rows.set(a.id, row);
    }
    for (const [node, label] of [[row.title, appName(a)], [row.category, t('category.' + a.category)],
      [row.state, stateLabel(a)], [row.summary, appSummary(a)]]) {
      if (node.textContent !== label) node.textContent = label;
    }
    row.summary.title = row.summary.textContent;
    row.icon.textContent = [...appName(a)][0]?.toUpperCase() || '';
    row.select.dataset.state = a.busy ? 'busy' : a.state;
    if (current) row.select.setAttribute('aria-current', 'true');
    else row.select.removeAttribute('aria-current');
    return row.el;
  };

  const draw = () => {
    const focus = document.activeElement?.dataset.focus;
    const filter = appView.filter || 'all';
    for (const { id, label, el } of filterButtons) {
      const n = data.apps.filter((a) => matchesAppFilter(a, id)).length;
      el.setAttribute('aria-pressed', String(id === filter));
      const text = id === 'updates' ? tp('ui.apps.updates_count', n) : `${t(label)} ${n}`;
      if (el.textContent !== text) el.textContent = text;
    }
    const q = search.value.trim().toLocaleLowerCase();
    const shown = data.apps.filter((a) => matchesAppFilter(a, filter) &&
      (!q || [appName(a), appSummary(a), t('category.' + a.category), a.id].join(' ').toLocaleLowerCase().includes(q)))
      .sort((a, b) => appName(a).localeCompare(appName(b), document.documentElement.lang));
    const active = shown.find((a) => a.id === appView.selected) || shown[0];
    const desired = shown.length ? shown.map((app) => appRow(viewState(app), app.id === active?.id)) : [empty];
    const keep = new Set(desired);
    for (const child of [...list.children]) if (!keep.has(child)) child.remove();
    let next = list.firstElementChild;
    for (const el of desired) {
      if (el !== next) list.insertBefore(el, next);
      next = el.nextElementSibling;
    }
    if (!restored && data.apps.length) {
      list.scrollTop = appView.scrollTop || 0;
      restored = true;
    }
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
      appView.djVersion = r.apps.find((app) => app.id === 'sb.dj')?.installed || '';
      updateNav();
      const pack = r.apps.find((a) => a.id === 'sb.language-pack');
      const localeVersion = pack?.enabled ? pack.installed : '';
      const localeChanged = appView.localeVersion !== undefined && appView.localeVersion !== localeVersion;
      appView.localeVersion = localeVersion;
      const builtin = BUILTIN.map(([id, category]) => ({ id, category, state: 'builtin', publisher: 'SoundBar' }));
      data = { ...r, apps: [...r.apps.filter((a) => !builtin.some((b) => b.id === a.id)), ...builtin] };
      if (localeChanged) ctx.reloadLanguage();
    } else {
      data.error = r.error || t('ui.status.disconnected');
    }
    draw();
    if (data.apps.some((a) => a.busy) || pending.size) timer = setTimeout(load, 650);
    else if (r.ok && !r.signed && !r.catalog_error && catalogWaits++ < 10) timer = setTimeout(load, 1200);
  };

  search.addEventListener('input', () => { appView.query = search.value; list.scrollTop = 0; draw(); });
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
