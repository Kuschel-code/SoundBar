import { h } from './dom.js';
import { t } from './i18n.js';

const clock = (seconds) => {
  const whole = Math.floor(seconds || 0);
  const hours = Math.floor(whole / 3600);
  const minutes = Math.floor(whole / 60) % 60;
  return `${hours ? `${hours}:${String(minutes).padStart(2, '0')}` : minutes}:${String(whole % 60).padStart(2, '0')}`;
};

function reel() {
  return h('span', { class: 'sb-cassette-reel' }, h('i'), h('i'), h('i'));
}

export function cassette(scope, { conn, hub, store }, source) {
  const audio = h('audio', { preload: 'metadata' });
  const reels = h('div', { class: 'sb-cassette-shell', 'aria-hidden': 'true' },
    reel(), h('span', { class: 'sb-cassette-tape' }), reel());
  const time = h('span', { class: 'sb-mono sb-rec-time' }, '0:00');
  const state = h('span', { class: 'sb-cassette-status sb-ellipsis', role: 'status' }, t('ui.recorder.ready'));
  const record = h('button', { type: 'button', class: 'sb-btn sb-rec', 'aria-pressed': 'false' }, '● ', t('ui.recorder.record'));
  const stop = h('button', { type: 'button', class: 'sb-btn' }, '■ ', t('ui.recorder.stop'));
  const play = h('button', { type: 'button', class: 'sb-btn' }, '▶ ', t('ui.recorder.play'));
  const peaks = h('path');
  const shape = h('svg', { viewBox: '0 0 384 40', preserveAspectRatio: 'none', 'aria-hidden': 'true' }, peaks);
  const seek = h('input', { type: 'range', min: 0, max: 1, step: 0.01, value: '0', 'aria-label': t('ui.recorder.position') });
  const waveform = h('div', { class: 'sb-cassette-waveform' }, shape, seek);
  const local = ['127.0.0.1', 'localhost', '[::1]'].includes(location.hostname);
  const folder = local ? h('button', { type: 'button', class: 'sb-btn sb-cassette-folder' }, t('ui.recorder.open_folder')) : null;
  const fileList = h('ul', { class: 'sb-cassette-files' });
  const files = h('details', { class: 'sb-cassette-saved', hidden: true },
    h('summary', null, t('ui.recorder.saved_files')), fileList);
  const el = h('div', { class: 'sb-cassette' }, reels, audio,
    h('div', { class: 'sb-cassette-body' },
      h('div', { class: 'sb-cassette-readout' }, time, state),
      waveform,
      h('div', { class: 'sb-cassette-actions' }, record, stop, play, source, folder),
      files));
  let reading = {}, pending = '', disposed = false, error = '', audioId = '', frame = 0;
  let listedFiles = [];
  scope.add(store.watch('recorder.loop', (enabled) => { audio.loop = !!enabled; }));
  folder?.addEventListener('click', async () => {
    folder.disabled = true;
    const reply = await conn.request('recorder', { action: 'open_folder' });
    if (disposed) return;
    folder.disabled = false;
    error = reply.ok ? '' : t('ui.recorder.folder_error');
    render();
  });

  const renderPosition = () => {
    const duration = Number.isFinite(audio.duration) && audio.duration > 0 ? audio.duration : 0;
    const progress = duration ? Math.min(1, audio.currentTime / duration) : 0;
    seek.max = String(duration || 1);
    if (seek.valueAsNumber !== audio.currentTime) seek.value = String(audio.currentTime);
    seek.disabled = !audioId || !duration;
    const elapsed = clock(audioId && !audio.ended ? audio.currentTime : reading.seconds);
    const position = duration ? `${elapsed} / ${clock(duration)}` : elapsed;
    if (time.textContent !== position) time.textContent = position;
    if (seek.getAttribute('aria-valuetext') !== position) seek.setAttribute('aria-valuetext', position);
    const played = `${(progress * 100).toFixed(2)}%`;
    if (waveform.style.getPropertyValue('--played') !== played) waveform.style.setProperty('--played', played);
  };
  const animatePosition = () => {
    renderPosition();
    frame = audio.paused || audio.ended ? 0 : requestAnimationFrame(animatePosition);
  };

  const render = () => {
    const active = !!reading.recording;
    const playing = !audio.paused && !audio.ended;
    reels.classList.toggle('is-recording', active);
    reels.classList.toggle('is-playing', playing);
    record.setAttribute('aria-pressed', String(active));
    record.disabled = pending || active;
    stop.disabled = pending || !active;
    play.disabled = pending || active || !reading.preview;
    source.disabled = pending || active;
    const playText = playing ? `Ⅱ ${t('ui.recorder.pause')}` : `▶ ${t('ui.recorder.play')}`;
    if (play.textContent !== playText) play.textContent = playText;
    renderPosition();
    const filename = reading.file?.split(/[\\/]/).at(-1);
    const status = error || (pending === 'stop' ? t('ui.recorder.saving') : active ? t('ui.recorder.recording') : filename || t('ui.recorder.ready'));
    if (state.textContent !== status) state.textContent = status;
    state.title = error || (!active ? reading.file || '' : '');
    const nextFiles = active ? [] : reading.files || (reading.file ? [reading.file] : []);
    if (nextFiles.length !== listedFiles.length || nextFiles.some((file, i) => file !== listedFiles[i])) {
      listedFiles = nextFiles;
      fileList.replaceChildren(...listedFiles.map((file) => h('li', { title: file }, file.split(/[\\/]/).at(-1))));
      files.hidden = !listedFiles.length;
    }
  };

  const clearPlayback = () => {
    audioId = '';
    audio.pause();
    if (audio.hasAttribute('src')) {
      audio.removeAttribute('src');
      audio.load();
    }
  };
  const update = (reply) => {
    if (disposed || !reply) return;
    if (audioId && (reply.recording || reply.preview !== audioId)) clearPlayback();
    reading = { ...reading, ...reply };
    if (reading.preview && !audioId) {
      const token = new URL(conn.url).searchParams.get('token') || '';
      audioId = reading.preview;
      audio.src = `/recording-preview?${new URLSearchParams({ id: audioId, token })}`;
    }
    if (Array.isArray(reply.waveform) || (!reading.preview && peaks.getAttribute('d'))) {
      const values = reading.preview ? reply.waveform : [];
      const step = 384 / Math.max(1, values.length);
      peaks.setAttribute('d', values.map((value, i) => {
        const height = 1 + 18 * Math.min(100, Math.max(0, Number(value) || 0)) / 100;
        return `M${(i * step + step / 2).toFixed(2)} ${(20 - height).toFixed(2)}v${(2 * height).toFixed(2)}`;
      }).join(' '));
      shape.style.setProperty('--wave-stroke', String(Math.min(3, step * 0.68)));
    }
    render();
  };
  const command = async (action) => {
    error = '';
    pending = action;
    if (action === 'start') clearPlayback();
    render();
    const reply = await conn.request('recorder', { action });
    if (disposed) return;
    pending = '';
    if (reply.ok) update(reply);
    else { error = reply.error || t('ui.recorder.ready'); render(); }
  };
  record.addEventListener('click', () => command('start'));
  stop.addEventListener('click', () => command('stop'));
  play.addEventListener('click', async () => {
    if (!audio.paused) { audio.pause(); return; }
    const id = reading.preview;
    if (!id) return;
    error = '';
    try { await audio.play(); }
    catch { if (audioId === id) { error = t('ui.recorder.playback_error'); clearPlayback(); } }
    render();
  });
  seek.addEventListener('input', () => { if (!seek.disabled) { audio.currentTime = seek.valueAsNumber; renderPosition(); } });
  audio.addEventListener('play', () => { if (!frame) frame = requestAnimationFrame(animatePosition); render(); });
  for (const event of ['pause', 'ended', 'loadedmetadata', 'seeking']) audio.addEventListener(event, render);
  audio.addEventListener('error', () => {
    if (audioId) { error = t('ui.recorder.playback_error'); clearPlayback(); render(); }
  });
  const status = async () => {
    const reply = await conn.request('recorder', { action: 'status' });
    if (reply.ok && !pending) update(reply);
  };
  scope.add(hub.onData((data) => {
    if (pending || !data.recorder) return;
    if (data.recorder.preview && reading.preview !== data.recorder.preview) status();
    update(data.recorder);
  }));
  scope.add(conn.onState((connection) => {
    if (connection === 'open') status();
    if (connection === 'closed') { clearPlayback(); reading = {}; render(); }
  }));
  scope.add(() => { disposed = true; cancelAnimationFrame(frame); clearPlayback(); });
  render();
  return { el, message: (message) => { error = message; render(); } };
}
