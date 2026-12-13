import { h, Scope } from './dom.js';
import { t } from './i18n.js';
import { hmeter, levelBar, toggle } from './controls.js';
import { busName, orderedTracks, stripName } from './console.js';
import { fold, referenceMatches } from './reference.js';

export function matrixPage(items, query, from, size) {
  const matches = items.filter((item) => !item.removed && referenceMatches(fold(item.name), query));
  const offset = Math.min(from, Math.max(0, Math.ceil(matches.length / size) - 1) * size);
  return { items: matches.slice(offset, offset + size), offset, total: matches.length };
}

// Number of outputs an input is sent to (removed outputs do not count).
export const activeSends = (buses, isOn) => buses.filter((bus) => !bus.removed && isOn(bus)).length;

export function renderMatrix(scope, { store, strips, buses, hub, matrixView }) {
  const view = matrixView;
  const content = h('div', { class: 'sb-matrix-wrap sb-scroll', tabindex: 0, role: 'region',
    'aria-label': t('ui.nav.matrix') });
  const commands = { strip: {}, bus: {} };
  const cellScope = new Scope();
  scope.add(() => cellScope.dispose());
  const limit = { strip: 16, bus: 8 };
  const inspectorScope = new Scope();
  scope.add(() => inspectorScope.dispose());
  const inspector = h('aside', { class: 'sb-matrix-inspector sb-scroll', 'aria-label': t('ui.matrix.inspector') });
  let shown = null;  // input the inspector is built for
  const routeOf = (strip, bus) => `strip[${strip.index}].route[${bus.index}]`;

  // The selected input: its row is marked and the inspector on the right shows its sends.
  function drawInspector(strip) {
    inspectorScope.dispose();
    shown = strip.index;
    const outs = buses.filter((bus) => !bus.removed).map((bus) => ({ ...bus, name: busName(store, bus) }));
    const count = h('div', { class: 'sb-hint', role: 'status' });
    const refresh = () => { count.textContent = t('ui.matrix.active_sends', { n: activeSends(outs, (bus) => store.get(routeOf(strip, bus), false)) }); };
    const sends = outs.map((bus) => {
      const level = levelBar(store, `strip[${strip.index}].layer[${bus.index}]`, { label: `${t('ui.console.level')} · ${bus.name}` });
      const row = h('div', { class: 'sb-matrix-send' }, h('span', { class: 'sb-ellipsis' }, bus.name), level.el);
      inspectorScope.add(level.dispose);
      inspectorScope.add(store.watch(routeOf(strip, bus), (on) => { row.classList.toggle('is-off', !on); refresh(); }));
      return row;
    });
    const setAll = (on) => { for (const bus of outs) store.set(routeOf(strip, bus), on); };
    inspector.replaceChildren(
      h('h2', { class: 'sb-insp-title' }, h('bdi', null, stripName(store, strip))), count,
      h('h3', { class: 'sb-label' }, t('ui.matrix.level_per_output')), ...sends,
      h('div', { class: 'sb-row-3' },
        h('button', { type: 'button', class: 'sb-btn', onclick: () => setAll(false) }, t('ui.matrix.clear_row')),
        h('button', { type: 'button', class: 'sb-btn', onclick: () => setAll(true) }, t('ui.matrix.send_to_all'))));
  }
  function select(index, inputs) {
    const strip = inputs.find((s) => s.index === index) || inputs[0];
    if (!strip) return;
    view.selected = strip.index;
    for (const row of content.querySelectorAll('tbody tr')) row.classList.toggle('is-selected', Number(row.dataset.strip) === strip.index);
    if (shown !== strip.index) drawInspector(strip);
  }
  let visibleInputs = [];
  const pick = (event) => {
    const row = event.target.closest?.('tbody tr[data-strip]');
    if (row && Number(row.dataset.strip) !== view.selected) select(Number(row.dataset.strip), visibleInputs);
  };
  content.addEventListener('click', pick);
  content.addEventListener('focusin', pick);

  const inputFilters = (kind, label) => {
    const field = h('input', { class: 'sb-search', type: 'search', 'aria-label': label,
      placeholder: label, 'data-focus': `matrix-filter-${kind}` });
    field.value = view[kind]?.query || '';
    view[kind] ||= { query: '', from: 0 };
    const position = h('output', { class: 'sb-mono', 'aria-live': 'polite' });
    const button = (direction, key, symbol) => h('button', { type: 'button', class: 'sb-btn',
      'aria-label': `${label} · ${t(key)}`, onclick: () => { view[kind].from += limit[kind] * direction; draw(); } }, symbol);
    const previous = button(-1, 'ui.matrix.previous', '‹');
    const next = button(1, 'ui.matrix.next', '›');
    commands[kind] = { position, previous, next };
    field.addEventListener('input', () => {
      Object.assign(view[kind], { query: field.value, from: 0 });
      draw();
    });
    return h('div', { class: 'sb-matrix-filter' }, field,
      h('div', { class: 'sb-matrix-page' }, previous, position, next));
  };

  function page(kind, tracks, nameOf) {
    const filter = view[kind];
    const byKey = new Map(tracks.map((track) => [`${kind}:${track.index}`, { ...track, name: nameOf(store, track) }]));
    const names = orderedTracks(store.get('ui.track_order'), [...byKey.keys()]).map((key) => byKey.get(key));
    const { items, offset, total } = matrixPage(names, filter.query, filter.from, limit[kind]);
    filter.from = offset;
    const { position, previous, next } = commands[kind];
    position.textContent = total ? `${offset + 1}–${offset + items.length} / ${total}` : '0';
    previous.disabled = offset === 0;
    next.disabled = offset + items.length >= total;
    return items;
  }

  function trackHeading(kind, track) {
    const level = hmeter();
    cellScope.add(hub.add(kind, track.index, 0, level));
    return h('th', { scope: kind === 'strip' ? 'row' : 'col', title: track.name },
      h('bdi', { class: 'sb-ellipsis' }, track.name), level.el);
  }

  function crossing(strip, bus) {
    const address = `strip[${strip.index}].`;
    const routeKey = address + `route[${bus.index}]`;
    const levelKey = address + `layer[${bus.index}]`;
    const path = `${strip.name} → ${bus.name}`;
    const cell = h('td', { class: 'sb-matrix-crossing' });
    const route = toggle(store, routeKey, bus.short, { cls: 'sb-matrix-route',
      title: `${t('ui.console.bus_assignment')} · ${path}` });
    const level = levelBar(store, levelKey, { label: `${t('ui.console.level')} · ${path}` });
    route.el.dataset.focus = routeKey;
    cellScope.add(route.dispose);
    cellScope.add(level.dispose);
    cellScope.add(store.watch(routeKey, (active) => cell.classList.toggle('is-routed', !!active)));
    cell.append(route.el, level.el);
    return cell;
  }

  function draw() {
    cellScope.dispose();
    const inputs = page('strip', strips, stripName);
    const outputs = page('bus', buses, busName);
    if (!inputs.length || !outputs.length) {
      content.replaceChildren(h('p', { class: 'sb-empty', role: 'status' }, t('ui.matrix.empty')));
      inspectorScope.dispose();
      inspector.replaceChildren();
      shown = null;
      return;
    }
    const heading = h('thead', null, h('tr', null,
      h('th', { scope: 'col', class: 'sb-matrix-corner' }, t('ui.matrix.input_output')),
      outputs.map((bus) => trackHeading('bus', bus))));
    const rows = h('tbody', null, inputs.map((strip) => h('tr', { 'data-strip': String(strip.index) },
      trackHeading('strip', strip), outputs.map((bus) => crossing(strip, bus)))));
    content.replaceChildren(h('table', { class: 'sb-matrix' }, heading, rows));
    visibleInputs = inputs;
    select(view.selected, inputs);
  }

  const filters = [inputFilters('strip', t('ui.matrix.filter_inputs')), inputFilters('bus', t('ui.matrix.filter_outputs'))];
  scope.add(store.watch('ui.track_order', draw));
  return h('section', { class: 'sb-routing' }, h('header', { class: 'sb-matrix-header' },
    h('h1', null, t('ui.nav.matrix')), h('p', { class: 'sb-matrix-sub' }, t('ui.welcome.matrix_desc')),
    h('div', { class: 'sb-matrix-filters' }, filters)),
    h('div', { class: 'sb-matrix-body' }, content, inspector));
}
