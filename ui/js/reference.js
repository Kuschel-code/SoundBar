import { h } from './dom.js';
import { enumLabel, hasKey, t } from './i18n.js';

let index;
export function referenceData() {
  index ??= fetch(new URL('../reference.json', import.meta.url)).then((reply) => {
    if (!reply.ok) throw new Error('Reference data is unavailable');
    return reply.json();
  }).catch((error) => { index = undefined; throw error; });
  return index;
}

export const fold = (text) => text.normalize('NFKD').replace(/[\u0300-\u036f]/g, '').toLocaleLowerCase();
const labels = { all: 'ui.apps.filter_all', parameter: 'ui.reference.parameters', feature: 'ui.apps.tab_features', app: 'ui.nav.apps' };

export function referenceMatches(text, query) {
  return fold(query).trim().split(/\s+/).every((part) => text.includes(part));
}

export function parameterNote(entry) {
  const key = `param.${entry.id}.note`;
  return hasKey(key) ? t(key) : entry.description;
}

export function renderReference(scope, ctx) {
  const view = ctx.referenceView;
  let entries = [], frame = 0, closed = false;
  const input = h('input', { class: 'sb-search', type: 'search', 'aria-label': t('ui.action.search'), placeholder: t('ui.action.search') });
  input.value = view.query || '';
  const list = h('div', { class: 'sb-reference-results', role: 'list' });
  const groupList = h('nav', { class: 'sb-reference-groups', 'aria-label': t('ui.nav.reference') });
  const heading = h('h2', { class: 'sb-reference-group-title' });
  const state = h('p', { class: 'sb-hint', role: 'status' });
  const filters = Object.entries(labels).map(([kind, key]) => h('button', { type: 'button', class: 'sb-btn', 'data-kind': kind,
    onclick: () => { view.kind = kind; draw(); } }, t(key)));

  function drawGroups(base) {
    const counts = new Map();
    for (const entry of base) counts.set(entry.group, (counts.get(entry.group) || 0) + 1);
    const names = [...counts.keys()].sort((a, b) => a.localeCompare(b));
    if (view.group && !counts.has(view.group)) view.group = '';
    const item = (value, label, count) => h('button', { type: 'button', class: 'sb-reference-group', 'aria-pressed': String((view.group || '') === value),
      onclick: () => { view.group = value; draw(); } }, h('span', { class: 'sb-ellipsis' }, label), h('span', { class: 'sb-reference-count' }, String(count)));
    groupList.replaceChildren(item('', t('ui.apps.filter_all'), base.length), ...names.map((name) => item(name, name, counts.get(name))));
  }

  function draw() {
    const kind = view.kind || 'all';
    for (const button of filters) button.setAttribute('aria-pressed', String(button.dataset.kind === kind));
    const base = entries.filter((entry) => (kind === 'all' || entry.kind === kind) && referenceMatches(entry.search, input.value));
    drawGroups(base);
    heading.textContent = view.group || t('ui.nav.reference');
    const hits = view.group ? base.filter((entry) => entry.group === view.group) : base;
    state.textContent = hits.length ? hits.length.toLocaleString() : t('ui.reference.empty');
    state.classList.toggle('sb-vis-hidden', hits.length > 0);
    list.replaceChildren(...hits.map((entry) => h('article', { class: 'sb-reference-entry', role: 'listitem' },
      h('h3', { class: 'sb-reference-title' }, entry.title),
      h('code', { class: 'sb-mono', dir: 'ltr' }, entry.id),
      h('div', { class: 'sb-reference-text' }, entry.detail ? h('p', null, entry.detail) : null,
        entry.options ? h('p', { class: 'sb-hint' }, entry.options) : null))));
  }

  input.addEventListener('input', () => {
    view.query = input.value;
    cancelAnimationFrame(frame);
    frame = requestAnimationFrame(draw);
  });
  scope.add(() => { closed = true; cancelAnimationFrame(frame); });
  referenceData().then(({ entries: raw }) => {
    if (closed) return;
    entries = raw.map((entry) => {
      const key = `${entry.kind === 'parameter' ? 'param' : entry.kind}.${entry.id}`;
      const title = t(key);
      const group = t(entry.group);
      const detail = entry.kind === 'parameter' ? parameterNote(entry) : t(`${key}.${entry.kind === 'feature' ? 'desc' : 'summary'}`);
      const options = entry.values ? Object.keys(entry.values).map((value) => enumLabel(entry.id, value)).join(' · ') :
        [entry.range?.join(' – '), entry.unit].filter(Boolean).join(' ');
      const search = fold([entry.id, entry.name, title, detail, entry.description, group, options, ...(entry.aliases || [])].join(' '));
      return { ...entry, title, group, detail, options, search };
    }).sort((a, b) => a.title.localeCompare(b.title));
    draw();
  }).catch(() => { if (!closed) state.textContent = t('ui.reference.error'); });
  return h('section', { class: 'sb-reference sb-scroll' },
    h('header', { class: 'sb-reference-bar' }, h('h1', null, t('ui.nav.reference'))),
    h('div', { class: 'sb-reference-body' },
      h('aside', { class: 'sb-reference-side' }, input, groupList),
      h('div', { class: 'sb-reference-main' },
        h('div', { class: 'sb-reference-head' }, heading,
          h('div', { class: 'sb-filters', role: 'group', 'aria-label': t('ui.nav.reference') }, filters), state), list)));
}
