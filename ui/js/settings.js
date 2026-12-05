// Settings page: language, console design, appearance, devices and engine.

import { h } from './dom.js';
import { t, paramLabel, enumLabel, availableLanguages } from './i18n.js';
import { deviceSelect, layoutInfo, stripName, busName } from './console.js';

function enumSelect(scope, store, key, values) {
  const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel(key) }, values.map((v) => h('option', { value: v }, enumLabel(key, v))));
  sel.addEventListener('change', () => store.set(key, sel.value));
  scope.add(store.watch(key, (v) => { sel.value = v; }));
  return sel;
}

function row(label, control, hint) {
  return h('div', { class: 'sb-set-row' },
    h('div', null, h('div', { class: 'sb-set-label' }, label), hint ? h('div', { class: 'sb-hint' }, hint) : null),
    h('div', { class: 'sb-set-ctl' }, control));
}

export function renderSettings(scope, ctx) {
  const { store } = ctx;

  const lang = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.language') },
    h('option', { value: 'system' }, t('ui.settings.language_system')),
    availableLanguages().map((l) => h('option', { value: l.code }, l.native === l.name ? l.native : `${l.native} – ${l.name}`)));
  lang.addEventListener('change', () => store.set('app.language', lang.value));
  scope.add(store.watch('app.language', (v) => { lang.value = v; }));

  const accent = h('input', { type: 'color', class: 'sb-color', 'aria-label': t('ui.settings.accent_color') });
  accent.addEventListener('change', () => store.set('ui.accent', accent.value));
  scope.add(store.watch('ui.accent', (v) => { accent.value = v || '#7FA7E8'; }));

  const scale = h('select', { class: 'sb-sel', 'aria-label': t('ui.settings.scaling') }, [75, 100, 125, 150, 175, 200].map((v) => h('option', { value: v }, v + ' %')));
  scale.addEventListener('change', () => store.set('ui.scale', Number(scale.value)));
  scope.add(store.watch('ui.scale', (v) => { scale.value = String(v); }));

  const { strips, buses } = layoutInfo(store, ctx.counts);
  const devRows = [
    ...buses.filter((b) => b.type !== 'virtual').map((b) =>
      row(`${busName(store, b)}${b.index === 0 ? ' · ' + t('ui.settings.master_clock') : ''}`,
        deviceSelect(scope, store, `bus[${b.index}].out.device`, ctx.devices, 'out', { allowDefault: b.index === 0 }))),
    ...strips.filter((s) => !s.virtual).map((s) =>
      row(stripName(store, s), deviceSelect(scope, store, `strip[${s.index}].in.device`, ctx.devices, 'in'))),
  ];

  return h('div', { class: 'sb-settings sb-scroll' },
    h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.general')),
      row(t('ui.settings.language'), lang, t('ui.settings.language_hint')),
      row(paramLabel('ui.console_design'), enumSelect(scope, store, 'ui.console_design', ['strips', 'matrix', 'focus']))),
    h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.appearance')),
      row(t('ui.settings.theme'), enumSelect(scope, store, 'ui.theme', ['dark', 'light', 'contrast'])),
      row(t('ui.settings.accent_color'), accent),
      row(t('ui.settings.scaling'), scale)),
    h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.devices')), devRows),
    h('section', { class: 'sb-set-group' }, h('h2', null, t('ui.settings.engine')),
      row(paramLabel('engine.sr_source'), enumSelect(scope, store, 'engine.sr_source', ['a1', 'preferred'])),
      row(paramLabel('engine.sr'), (() => {
        const sel = h('select', { class: 'sb-sel', 'aria-label': paramLabel('engine.sr') },
          [32000, 44100, 48000, 88200, 96000, 176400, 192000].map((v) => h('option', { value: v }, v.toLocaleString() + ' Hz')));
        sel.addEventListener('change', () => store.set('engine.sr', Number(sel.value)));
        scope.add(store.watch('engine.sr', (v) => { sel.value = String(v); }));
        return sel;
      })())));
}
