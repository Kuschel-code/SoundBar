// App Manager page (docs/apps.md 2): a dense list with one main button per app, filters and a detail pane.

import { h, Scope } from './dom.js';
import { t, tp } from './i18n.js';
import { setInstalledApps } from './features.js';

const FILTERS = ['all', 'installed', 'updates', 'available'];

// Features of the catalog that are part of SoundBar itself (nothing to install).
const BUILTIN = [['sb.macro-buttons', 'control'], ['sb.device-checker', 'tools'], ['sb.asio-bridge', 'tools'], ['sb.web-remote', 'network'], ['sb.mqtt', 'network'], ['sb.vban-video', 'network']];

function appName(a) {
  const k = 'app.' + a.id;
  const v = t(k);
  return v === a.id.split('.').pop() ? a.name : v;
}
function appSummary(a) {
  const v = t('app.' + a.id + '.summary');
  return v === 'summary' ? a.summary : v;
}
function stateLabel(a) {
  if (a.busy) return t('ui.state.downloading');
  if (a.state === 'builtin') return t('ui.apps.filter_builtin');
  if (a.state === 'installed') return a.enabled ? t('ui.state.on') : t('ui.state.off');
  if (a.state === 'update') return t('ui.state.update_available');
  if (a.state === 'incompatible') return t('ui.state.incompatible');
  return t('ui.state.available');
}

export function renderApps(scope, ctx) {
  const { conn } = ctx;
  let data = { apps: [], categories: {} };
  let filter = 'all', query = '', selected = null, message = '';
  const list = h('div', { class: 'sb-applist sb-scroll', role: 'list' });
  const detail = h('aside', { class: 'sb-appdetail sb-scroll', 'aria-label': t('ui.apps.tab_overview') });
  const filterBox = h('div', { class: 'sb-filters', role: 'group' });
  const msg = h('div', { class: 'sb-hint', role: 'status' });
  const search = h('input', { class: 'sb-search', type: 'search', placeholder: t('ui.apps.search_placeholder'), 'aria-label': t('ui.action.search') });
  const detailScope = new Scope();
  scope.add(() => detailScope.dispose());

  const act = async (op, a, extra = {}) => {
    a.busy = true;
    draw();
    const r = await conn.request(op, { app: a.id, ...extra });
    message = r.ok ? '' : (r.error || 'error');
    await load();
  };

  const removeButton = (a) => h('button', { type: 'button', class: 'sb-btn', onclick: () => { if (confirm(t('ui.apps.remove_confirm', { app: appName(a) }))) act('app_remove', a, { keep_settings: false }); } }, t('ui.action.remove'));

  const mainButton = (a) => {
    if (a.state === 'builtin') return h('span', { class: 'sb-hint' }, t('ui.apps.filter_builtin'));
    if (a.busy) return h('span', { class: 'sb-hint' }, t('ui.state.downloading'));
    if (a.state === 'update') return h('button', { type: 'button', class: 'sb-btn', onclick: () => act('app_install', a, { version: a.latest }) }, t('ui.action.update'));
    if (a.state === 'installed') return removeButton(a);
    if (a.state === 'incompatible') return h('span', { class: 'sb-hint' }, t('ui.apps.needs_newer', { version: a.needs || '?' }));
    return h('button', { type: 'button', class: 'sb-btn', onclick: () => act('app_install', a) }, t('ui.action.install'));
  };

  const drawDetail = () => {
    detailScope.dispose();
    const a = data.apps.find((x) => x.id === selected) || data.apps[0];
    if (!a) {
      detail.replaceChildren();
      return;
    }
    detail.replaceChildren(...[
      h('h2', { class: 'sb-insp-title' }, appName(a), ' ', h('span', { class: 'sb-mono sb-hint' }, a.installed || a.latest || '')),
      h('p', null, appSummary(a)),
      h('div', { class: 'sb-row-3' }, mainButton(a),
        a.state === 'update' ? removeButton(a) : null,
        a.state === 'installed' || a.state === 'update'
          ? h('button', { type: 'button', class: 'sb-btn', onclick: () => act('app_enable', a, { enabled: !a.enabled }) }, a.enabled ? t('ui.action.turn_off') : t('ui.action.turn_on'))
          : null),
      h('dl', { class: 'sb-facts' },
        h('dt', null, t('ui.apps.publisher')), h('dd', null, a.publisher || 'SoundBar'),
        h('dt', null, t('ui.apps.version')), h('dd', { class: 'sb-mono' }, a.latest || '–'),
        h('dt', null, t('ui.apps.size')), h('dd', { class: 'sb-mono' }, a.size ? (a.size / 1048576).toFixed(1) + ' MB' : '–'),
        h('dt', null, t('ui.apps.verification')), h('dd', null, data.signed ? t('ui.apps.signed') : '–')),
      h('h3', { class: 'sb-label' }, t('ui.apps.tab_permissions')),
      h('ul', { class: 'sb-perms' }, (a.permissions || []).map((p) => h('li', null, t('permission.' + p)))),
      a.changelog ? h('h3', { class: 'sb-label' }, t('ui.apps.tab_changes')) : null,
      a.changelog ? h('pre', { class: 'sb-changelog' }, a.changelog) : null].filter(Boolean));
  };

  const draw = () => {
    filterBox.replaceChildren(...FILTERS.map((f) => {
      const n = data.apps.filter((a) => matches(a, f)).length;
      return h('button', { type: 'button', class: 'sb-btn', 'aria-pressed': f === filter ? 'true' : 'false', onclick: () => { filter = f; draw(); } },
        (f === 'updates' ? tp('ui.apps.updates_count', n) : t(f === 'all' ? 'ui.apps.filter_all' : f === 'installed' ? 'ui.state.installed' : 'ui.state.available') + ' ' + n));
    }));
    const q = query.trim().toLowerCase();
    const shown = data.apps.filter((a) => matches(a, filter) && (!q || (appName(a) + ' ' + appSummary(a) + ' ' + a.id).toLowerCase().includes(q)));
    list.replaceChildren(...shown.map((a) => h('div', { class: 'sb-approw', role: 'listitem', 'aria-current': a.id === selected ? 'true' : null },
      h('button', { type: 'button', class: 'sb-appname', onclick: () => { selected = a.id; draw(); } },
        h('span', { class: 'sb-strip-name' }, appName(a)), h('span', { class: 'sb-hint sb-ellipsis' }, appSummary(a))),
      h('span', { class: 'sb-hint' }, t('category.' + a.category)),
      h('span', { class: 'sb-mono sb-hint' }, a.installed || a.latest || ''),
      h('span', { class: 'sb-hint' }, stateLabel(a)),
      mainButton(a))));
    if (shown.length === 0) list.append(h('div', { class: 'sb-hint sb-empty' }, data.error || t('ui.apps.none')));
    msg.textContent = message;
    drawDetail();
  };

  const matches = (a, f) => f === 'all' || (f === 'installed' && (a.state === 'installed' || a.state === 'update' || a.state === 'builtin')) ||
    (f === 'updates' && a.state === 'update') || (f === 'available' && a.state === 'available');

  const load = async () => {
    const r = await conn.request('apps');
    data = r.ok ? r : { apps: [], error: r.error };
    for (const a of data.apps) a.busy = false;
    setInstalledApps(ctx, data.apps);
    for (const [id, category] of BUILTIN) if (!data.apps.some((a) => a.id === id)) data.apps.push({ id, name: id, summary: '', category, state: 'builtin', publisher: 'SoundBar' });
    draw();
  };

  search.addEventListener('input', () => { query = search.value; draw(); });
  const check = h('button', { type: 'button', class: 'sb-btn', onclick: async () => { await conn.request('apps_refresh'); await load(); } }, t('ui.action.check_now'));
  load();
  return h('div', { class: 'sb-apps' },
    h('div', { class: 'sb-apps-top' }, search, filterBox, check, msg),
    h('div', { class: 'sb-apps-body' }, list, detail));
}
