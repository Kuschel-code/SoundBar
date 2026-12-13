// Macro buttons page: a grid of buttons that run scripts (push: on while held, toggle: on/off),
// optional global hotkeys. "Edit" turns the grid into a form; "Save" sends the list to the engine.

import { h } from './dom.js';
import { t } from './i18n.js';

function comboFromEvent(e) {
  const k = e.key;
  if (['Control', 'Alt', 'Shift', 'Meta', 'OS'].includes(k)) return null;
  const mods = [];
  if (e.ctrlKey) mods.push('Ctrl');
  if (e.altKey) mods.push('Alt');
  if (e.shiftKey) mods.push('Shift');
  if (e.metaKey) mods.push('Win');
  let key = e.code || k;
  if (/^Key[A-Z]$/.test(key)) key = key.slice(3);
  else if (/^Digit\d$/.test(key)) key = key.slice(5);
  else if (/^Numpad\d$/.test(key)) key = 'Num' + key.slice(6);
  else if (/^F\d{1,2}$/.test(key)) { /* F1 … F24 */ }
  else {
    const names = { Space: 'Space', Enter: 'Enter', Tab: 'Tab', Escape: 'Esc', Insert: 'Insert', Delete: 'Delete', Home: 'Home', End: 'End',
      PageUp: 'PageUp', PageDown: 'PageDown', ArrowUp: 'Up', ArrowDown: 'Down', ArrowLeft: 'Left', ArrowRight: 'Right', Pause: 'Pause',
      NumpadAdd: 'NumAdd', NumpadSubtract: 'NumSubtract', NumpadMultiply: 'NumMultiply', NumpadDivide: 'NumDivide', NumpadDecimal: 'NumDecimal',
      MediaPlayPause: 'MediaPlay', MediaTrackNext: 'MediaNext', MediaTrackPrevious: 'MediaPrev', MediaStop: 'MediaStop' };
    key = names[key];
    if (!key) return null;
  }
  return [...mods, key].join('+');
}

export { comboFromEvent };

export function renderMacros(scope, ctx) {
  const { conn, store } = ctx;
  const root = h('div', { class: 'sb-macros sb-scroll' });
  let buttons = [];
  let editing = false;
  let hotkeysSupported = true;
  const status = h('div', { class: 'sb-hint', role: 'status' });

  const load = async () => {
    const r = await conn.request('macro', { action: 'list' });
    buttons = r.buttons || [];
    hotkeysSupported = r.hotkeys !== false;
    draw();
  };

  const press = async (i, down) => {
    await conn.request('macro', { action: down ? 'press' : 'release', index: i });
    if (buttons[i]?.mode === 'toggle' && down) {
      buttons[i].state = !buttons[i].state;
      draw();
    }
  };

  function grid() {
    const cols = Math.max(1, Number(store.get('macro.columns', 4)) || 4);
    if (!buttons.length) return h('p', { class: 'sb-empty' }, t('ui.macros.empty'));
    return h('div', { class: 'sb-macro-grid', style: { gridTemplateColumns: `repeat(${cols}, minmax(0, 1fr))` } },
      buttons.map((b, i) => {
        const el = h('button', { type: 'button', class: 'sb-macro', 'aria-pressed': b.mode === 'toggle' ? String(!!b.state) : null,
          style: b.color ? { '--macro': b.color } : null },
        h('div', { class: 'sb-macro-top' }, h('span', { class: 'sb-macro-dot', 'aria-hidden': 'true' }),
          b.hotkey ? h('span', { class: 'sb-macro-key sb-mono' }, b.hotkey) : null),
        h('span', { class: 'sb-macro-label' }, b.label || `${t('ui.macros.button')} ${i + 1}`));
        if (b.mode === 'toggle') el.addEventListener('click', () => press(i, true));
        else {
          let held = false;
          const up = () => { if (held) { held = false; el.classList.remove('is-down'); press(i, false); } };
          el.addEventListener('pointerdown', (e) => { held = true; el.classList.add('is-down'); el.setPointerCapture?.(e.pointerId); press(i, true); });
          el.addEventListener('pointerup', up);
          el.addEventListener('pointercancel', up);
          el.addEventListener('keydown', (e) => { if ((e.key === ' ' || e.key === 'Enter') && !held) { e.preventDefault(); held = true; press(i, true); } });
          el.addEventListener('keyup', (e) => { if (e.key === ' ' || e.key === 'Enter') up(); });
        }
        return el;
      }));
  }

  function editor() {
    const rows = buttons.map((b, i) => {
      const label = h('input', { class: 'sb-in', value: b.label || '', 'aria-label': t('ui.macros.label'), oninput: (e) => { b.label = e.target.value; } });
      const mode = h('select', { class: 'sb-sel', 'aria-label': t('ui.macros.mode'), onchange: (e) => { b.mode = e.target.value; } },
        ['push', 'toggle'].map((m) => h('option', { value: m, selected: b.mode === m }, t('ui.macros.mode_' + m))));
      const hotkey = h('input', { class: 'sb-in sb-mono', value: b.hotkey || '', readonly: true, placeholder: t('ui.macros.hotkey_hint'),
        'aria-label': t('ui.macros.hotkey'), disabled: !hotkeysSupported });
      hotkey.addEventListener('keydown', (e) => {
        e.preventDefault();
        if (e.key === 'Backspace' || e.key === 'Delete') { b.hotkey = ''; hotkey.value = ''; return; }
        const c = comboFromEvent(e);
        if (c) { b.hotkey = c; hotkey.value = c; }
      });
      const color = h('input', { type: 'color', class: 'sb-color', value: b.color || '#7fa7e8', 'aria-label': t('ui.macros.color'), onchange: (e) => { b.color = e.target.value; } });
      const on = h('textarea', { class: 'sb-in sb-mono sb-script', rows: 2, 'aria-label': t('ui.macros.on'), placeholder: 'Strip(0).Mute = 0', oninput: (e) => { b.on = e.target.value; } }, b.on || '');
      const off = h('textarea', { class: 'sb-in sb-mono sb-script', rows: 2, 'aria-label': t('ui.macros.off'), placeholder: 'Strip(0).Mute = 1', oninput: (e) => { b.off = e.target.value; } }, b.off || '');
      const del = h('button', { type: 'button', class: 'sb-btn', onclick: () => { buttons.splice(i, 1); draw(); } }, t('ui.action.remove'));
      return h('fieldset', { class: 'sb-macro-edit' }, h('legend', null, `${t('ui.macros.button')} ${i + 1}`),
        h('div', { class: 'sb-macro-edit-row' }, label, mode, hotkey, color, del),
        h('label', { class: 'sb-hint' }, t('ui.macros.on')), on,
        h('label', { class: 'sb-hint' }, t('ui.macros.off')), off);
    });
    const add = h('button', { type: 'button', class: 'sb-btn', onclick: () => { buttons.push({ label: '', mode: 'push', hotkey: '', on: '', off: '' }); draw(); } }, t('ui.macros.add'));
    return h('div', null, h('p', { class: 'sb-hint' }, t('ui.macros.script_hint')), rows, add);
  }

  function draw() {
    const edit = h('button', { type: 'button', class: 'sb-btn sb-primary', 'aria-pressed': String(editing), onclick: async () => {
      if (editing) {
        const r = await conn.request('macro', { action: 'set', buttons });
        status.textContent = r.ok ? '' : (r.error || '');
        if (!r.ok) return;
      }
      editing = !editing;
      await load();
    } }, editing ? t('ui.action.save') : t('ui.macros.edit'));
    const cancel = editing ? h('button', { type: 'button', class: 'sb-btn', onclick: () => { editing = false; load(); } }, t('ui.action.cancel')) : null;
    root.replaceChildren(
      h('div', { class: 'sb-macro-bar' }, h('h1', null, t('ui.nav.macros')), h('p', { class: 'sb-macro-sub' }, t('ui.macros.script_hint')),
        h('span', { class: 'sb-spacer' }), cancel, edit),
      status,
      editing ? editor() : grid());
  }

  load();
  scope.add(store.watch('macro.columns', () => { if (!editing) draw(); }));
  return root;
}
