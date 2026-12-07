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

export function cassette(scope, { conn, hub }, source) {
  const audio = h('audio', { preload: 'none' });
  const reels = h('div', { class: 'sb-cassette-shell', 'aria-hidden': 'true' },
    reel(), h('span', { class: 'sb-cassette-tape' }), reel());
  const time = h('span', { class: 'sb-mono sb-rec-time' }, '0:00');
  const state = h('span', { class: 'sb-cassette-status sb-ellipsis', role: 'status' }, t('ui.recorder.ready'));
  const record = h('button', { type: 'button', class: 'sb-btn sb-rec', 'aria-pressed': 'false' }, '● ', t('ui.recorder.record'));
  const stop = h('button', { type: 'button', class: 'sb-btn' }, '■ ', t('ui.recorder.stop'));
  const play = h('button', { type: 'button', class: 'sb-btn' }, '▶ ', t('ui.recorder.play'));
  const el = h('div', { class: 'sb-cassette' }, reels, audio,
    h('div', { class: 'sb-cassette-body' },
      h('div', { class: 'sb-cassette-readout' }, time, state),
      h('div', { class: 'sb-cassette-actions' }, record, stop, play, source)));
  let reading = {}, pending = false, disposed = false, error = '', audioId = '';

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
    const elapsed = clock(audioId && !audio.ended ? audio.currentTime : reading.seconds);
    if (time.textContent !== elapsed) time.textContent = elapsed;
    const filename = reading.file?.split(/[\\/]/).at(-1);
    const status = error || (active ? t('ui.recorder.recording') : filename || t('ui.recorder.ready'));
    if (state.textContent !== status) state.textContent = status;
    state.title = error || (!active ? reading.file || '' : '');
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
    render();
  };
  const command = async (action) => {
    error = '';
    pending = true;
    if (action === 'start') clearPlayback();
    render();
    const reply = await conn.request('recorder', { action });
    if (disposed) return;
    pending = false;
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
    if (audioId !== id) {
      const token = new URL(conn.url).searchParams.get('token') || '';
      audioId = id;
      audio.src = `/recording-preview?${new URLSearchParams({ id, token })}`;
    }
    try { await audio.play(); }
    catch { if (audioId === id) { error = t('ui.recorder.playback_error'); clearPlayback(); } }
    render();
  });
  for (const event of ['play', 'pause', 'ended', 'timeupdate']) audio.addEventListener(event, render);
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
  scope.add(() => { disposed = true; clearPlayback(); });
  render();
  return { el, message: (message) => { error = message; render(); } };
}
