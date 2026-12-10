// Soundboard page (Soundboard app): pads that play local audio clips into the soundboard channel.

import { h, Scope } from './dom.js';
import { t } from './i18n.js';
import { importPad } from './soundboard-import.js';
import { paramRows } from './forms.js';

const base = (i) => `soundboard.page[0].pad[${i}]`;

export function renderSoundboard(scope, ctx) {
  const { conn, store } = ctx;
  const count = Math.max(1, Math.min(64, Number(store.get('soundboard.pads', 16)) || 16));
  const columns = Math.max(1, Math.min(16, Number(store.get('soundboard.columns', 4)) || 4));
  let selected = 0;
  let edit = false;
  let editorScope = null;
  let closed = false, importing = false, hotkeys = false, invalidKeys = [];
  let previewPad = -1;
  const local = ['127.0.0.1', 'localhost', '[::1]'].includes(location.hostname);
  const audition = new Audio();
  const chooser = h('input', { type: 'file', hidden: true, accept: 'audio/*,.wav,.mp3,.flac,.ogg,.opus,.aac,.m4a,.aif,.aiff' });
  let pickPad = 0;
  let previewButton, importButton, keyFeedback;
  const grid = h('div', { class: 'sb-pads', style: { '--cols': String(columns) } });
  const info = h('p', { class: 'sb-hint', role: 'status' });
  const editor = h('div', { class: 'sb-pad-editor' });
  const buttons = [];

  const ui = (key) => t('ui.soundboard.' + key);
  const updateTools = () => {
    if (previewButton) {
      previewButton.disabled = !store.get(base(selected) + '.file', '');
      previewButton.textContent = ui(previewPad === selected ? 'stop_preview' : 'preview');
    }
    if (importButton) importButton.disabled = importing;
    if (keyFeedback) keyFeedback.textContent = hotkeys && invalidKeys[selected] ? ui('invalid_hotkey') : '';
  };
  const stopPreview = () => {
    previewPad = -1;
    audition.pause();
    audition.removeAttribute('src');
    audition.load();
    updateTools();
  };
  audition.addEventListener('ended', stopPreview);
  const playPreview = (pad) => {
    if (previewPad === pad) { stopPreview(); return; }
    const token = new URL(conn.url).searchParams.get('token') || '';
    const query = new URLSearchParams({ pad, token });
    previewPad = pad;
    audition.src = '/soundboard-preview?' + query;
    updateTools();
    audition.play().catch((error) => {
      if (previewPad !== pad || error.name === 'AbortError') return;
      stopPreview();
      info.textContent = ui('import_error');
    });
  };
  const decode = async (pad, file) => {
    if (!local || !file || importing || closed) return;
    if (previewPad === pad) stopPreview();
    importing = true;
    updateTools();
    info.textContent = ui('importing');
    const imported = await importPad(file, pad, (params) => conn.request('soundboard_import', params), () => closed);
    importing = false;
    if (closed) return;
    info.textContent = imported ? '' : ui('import_error');
    if (imported) await store.load([base(pad)]);
    draw();
  };
  chooser.addEventListener('change', () => {
    const [file] = chooser.files;
    chooser.value = '';
    decode(pickPad, file);
  });
  const labelOf = (i) => store.get(base(i) + '.label', '') || String(store.get(base(i) + '.file', '')).split(/[\\/]/).pop() || String(i + 1);
  const draw = () => {
    buttons.forEach((b, i) => {
      b.textContent = labelOf(i);
      b.style.setProperty('--pad', store.get(base(i) + '.color', '') || '');
      b.classList.toggle('sel', edit && i === selected);
      b.classList.toggle('empty', !store.get(base(i) + '.file', ''));
    });
    updateTools();
  };
  const drawEditor = () => {
    editorScope?.dispose();
    editorScope = null;
    previewButton = importButton = keyFeedback = null;
    editor.replaceChildren();
    if (!edit) return;
    editorScope = new Scope();
    const pad = base(selected);
    const excluded = ['target', 'import_label', 'start_ms', 'end_ms', ...(!hotkeys ? ['hotkey'] : [])];
    if (local) {
      importButton = h('button', { type: 'button', class: 'sb-btn', onclick: () => { pickPad = selected; chooser.click(); } }, ui('import_file'));
      previewButton = h('button', { type: 'button', class: 'sb-btn', onclick: () => playPreview(selected) }, ui('preview'));
    }
    keyFeedback = h('p', { class: 'sb-hint', role: 'status' });
    editor.append(h('h3', null, `${selected + 1} · ${labelOf(selected)}`),
      local ? h('div', { class: 'sb-pad-tools' }, importButton, previewButton,
        h('span', { class: 'sb-hint' }, ui('preview_device'))) : null,
      paramRows(editorScope, ctx, [pad], { arrays: true, exclude: excluded.map((key) => `${pad}.${key}`) }), keyFeedback);
    updateTools();
  };
  scope.add(() => {
    closed = true;
    stopPreview();
    editorScope?.dispose();
  });
  const send = async (action, pad) => {
    const r = await conn.request('soundboard', { action, pad });
    if (!closed && !importing) info.textContent = r.ok ? (r.errors?.[pad] ? ui('import_error') : '') : (r.error === 'soundboard_file_error' ? ui('import_error') : r.error || '');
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
    if (local) {
      b.addEventListener('dragover', (e) => { if (e.dataTransfer.types.includes('Files')) e.preventDefault(); });
      b.addEventListener('drop', (e) => {
        if (!e.dataTransfer.files.length) return;
        e.preventDefault();
        decode(i, e.dataTransfer.files[0]);
      });
    }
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
    if (!r.ok || closed) return;
    if (r.enabled === false && previewPad !== -1) stopPreview();
    invalidKeys = r.invalid_hotkeys || [];
    if (hotkeys !== !!r.global_hotkeys) {
      hotkeys = !!r.global_hotkeys;
      drawEditor();
    }
    updateTools();
    buttons.forEach((b, i) => b.classList.toggle('playing', (r.playing || []).includes(i)));
  }, 200);
  scope.add(() => clearInterval(timer));
  return h('div', { class: 'sb-eqpage sb-scroll' },
    h('div', { class: 'sb-eq-top' }, stopAll, editBtn, paramRows(scope, ctx, ['soundboard.gain'])), grid, info, editor, chooser);
}
