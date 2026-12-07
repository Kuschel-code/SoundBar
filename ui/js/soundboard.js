// Soundboard page (Soundboard app): pads that play WAV files into the soundboard channel.

import { h, Scope } from './dom.js';
import { t } from './i18n.js';
import { paramRows } from './forms.js';

const base = (i) => `soundboard.page[0].pad[${i}]`;

export function renderSoundboard(scope, ctx) {
  const { conn, store } = ctx;
  const count = Math.max(1, Math.min(64, Number(store.get('soundboard.pads', 16)) || 16));
  const columns = Math.max(1, Math.min(16, Number(store.get('soundboard.columns', 4)) || 4));
  let selected = 0;
  let edit = false;
  let editorScope = null;
  const grid = h('div', { class: 'sb-pads', style: { '--cols': String(columns) } });
  const info = h('p', { class: 'sb-hint', role: 'status' });
  const editor = h('div', { class: 'sb-pad-editor' });
  const buttons = [];

  const labelOf = (i) => store.get(base(i) + '.label', '') || String(store.get(base(i) + '.file', '')).split(/[\\/]/).pop() || String(i + 1);
  const draw = () => {
    buttons.forEach((b, i) => {
      b.textContent = labelOf(i);
      b.style.setProperty('--pad', store.get(base(i) + '.color', '') || '');
      b.classList.toggle('sel', edit && i === selected);
      b.classList.toggle('empty', !store.get(base(i) + '.file', ''));
    });
  };
  const drawEditor = () => {
    editorScope?.dispose();
    editorScope = null;
    editor.replaceChildren();
    if (!edit) return;
    editorScope = new Scope();
    const pad = base(selected);
    editor.append(h('h3', null, `${selected + 1} · ${labelOf(selected)}`),
      paramRows(editorScope, ctx, [pad], { arrays: true, exclude: ['target', 'hotkey', 'start_ms', 'end_ms'].map((key) => `${pad}.${key}`) }));
  };
  scope.add(() => editorScope?.dispose());
  const send = async (action, pad) => {
    const r = await conn.request('soundboard', { action, pad });
    info.textContent = r.ok ? ((r.errors && r.errors[pad]) || '') : (r.error || '');
    return r;
  };
  for (let i = 0; i < count; i++) {
    const b = h('button', { type: 'button', class: 'sb-pad' });
    let held = false;
    const holdMode = () => store.get(base(i) + '.mode', 'restart') === 'hold';
    const hold = () => {
      if (held) return;
      held = true;
      send('play', i);
    };
    const release = () => {
      if (!held) return;
      held = false;
      send('stop', i);
    };
    b.addEventListener('click', (e) => {
      if (edit) { selected = i; draw(); drawEditor(); }
      else if (!holdMode() || e.detail === 0) send('play', i);
    });
    b.addEventListener('pointerdown', (e) => {
      if (edit || e.button !== 0 || !holdMode()) return;
      b.setPointerCapture(e.pointerId);
      hold();
    });
    for (const event of ['pointerup', 'pointercancel', 'lostpointercapture', 'blur']) b.addEventListener(event, release);
    const activationKey = (e) => e.key === 'Enter' || e.key === ' ';
    b.addEventListener('keydown', (e) => {
      if (edit || !holdMode() || !activationKey(e)) return;
      e.preventDefault();
      hold();
    });
    b.addEventListener('keyup', (e) => {
      if (!held || !activationKey(e)) return;
      e.preventDefault();
      release();
    });
    scope.add(release);
    buttons.push(b);
    grid.append(b);
  }
  store.load(['soundboard', ...Array.from({ length: count }, (_, i) => base(i))]).then(draw);
  scope.add(store.watchAll((v, key) => { if (key.startsWith('soundboard.')) draw(); }));
  draw();

  const stopAll = h('button', { type: 'button', class: 'sb-btn', onclick: () => send('stop_all', -1) }, '■ ' + t('ui.recorder.stop'));
  const editBtn = h('label', { class: 'sb-details-toggle' }, h('input', { type: 'checkbox' }), '✎ ' + t('ui.apps.tab_settings'));
  editBtn.querySelector('input').addEventListener('change', (e) => { edit = e.target.checked; draw(); drawEditor(); });
  const timer = setInterval(async () => {
    if (document.hidden || conn.state !== 'open') return;
    const r = await conn.request('soundboard', { action: 'status' });
    if (r.ok) buttons.forEach((b, i) => b.classList.toggle('playing', (r.playing || []).includes(i)));
  }, 200);
  scope.add(() => clearInterval(timer));
  return h('div', { class: 'sb-eqpage sb-scroll' },
    h('div', { class: 'sb-eq-top' }, stopAll, editBtn, paramRows(scope, ctx, ['soundboard.gain'])), grid, info, editor);
}
