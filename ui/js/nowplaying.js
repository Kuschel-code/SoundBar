// What plays on this PC (Spotify, YouTube in the browser, players): cover, title, artist and position. The tracks of the
// console show it next to the track that is fed from that program. Polled once every 1.5 s while the window is visible.

const listeners = new Set();
let latest = [];
let started = false;

// Calls fn(sessions) now and when the Windows media snapshot changes.
export function onMedia(fn) {
  listeners.add(fn);
  fn(latest);
  return () => listeners.delete(fn);
}

// Position in seconds right now (the engine reports it once per poll; it runs on from there).
export function mediaPosition(m, now = performance.now()) {
  if (!(m.duration > 0)) return 0;
  const elapsed = m.playing ? Math.max(0, now - m.at) / 1000 : 0;
  return Math.max(0, Math.min(m.duration, m.position + elapsed));
}

export function mediaMatchesDevice(device, app) {
  if (!device.startsWith('app:')) return false;
  const exe = device.slice(4).split(/[\\/]/).at(-1).replace(/\.exe$/i, '').toLowerCase();
  if (!exe) return false;
  const source = app.toLowerCase();
  if (source.split(/[\\/]/).at(-1).replace(/\.exe$/, '') === exe) return true;
  const tokens = source.split(/[^a-z0-9]+/);
  return tokens.includes(exe) || (exe === 'spotify' && tokens.includes('spotifymusic')) ||
    (exe === 'msedge' && tokens.includes('microsoftedge')) || (exe === 'opera' && tokens.includes('operagx'));
}

export function mediaForDevice(device, sessions) {
  const matches = sessions.filter((session) => mediaMatchesDevice(device, session.app));
  return matches.find((session) => session.playing) || matches[0] || null;
}

export function startMedia(ctx) {
  if (started) return;
  started = true;
  const { conn, store } = ctx;
  const covers = new Map();
  const publish = (sessions) => { latest = sessions; for (const fn of listeners) fn(latest); };
  const reset = () => {
    covers.clear();
    if (latest.length) publish([]);
  };
  const readSessions = async () => {
    const reply = await conn.request('now_playing', { sessions: true });
    if (!reply.ok || !reply.available || store.get('ui.now_playing', true) === false) { reset(); return; }
    const list = (reply.sessions || [reply]).filter((s) => (s.active ?? s.playing) && (s.title || s.artist));
    const now = performance.now();
    const active = new Set(list.map((s) => s.track));
    for (const track of covers.keys()) if (!active.has(track)) covers.delete(track);
    const sessions = list.map((s) => ({ playing: !!s.playing, title: s.title || '', artist: s.artist || '',
      app: String(s.app || ''), track: s.track, cover: covers.get(s.track) || '', hasCover: !!s.has_thumb,
      position: s.position || 0, duration: s.duration || 0, at: now }));
    publish(sessions);

    const visible = new Set();
    for (let i = 0; i < ctx.counts.strips; i++) {
      const device = String(store.get(`strip[${i}].in.device`, '') || '');
      const selected = mediaForDevice(device, sessions);
      if (selected?.hasCover && !selected.cover) visible.add(selected.track);
    }
    const missing = [...visible].slice(0, 3);
    await Promise.all(missing.map(async (track) => {
      const result = await conn.request('now_playing', { thumb: true, ...(reply.sessions ? { track } : {}) });
      if (result.ok && result.track === track && result.thumb?.startsWith('data:image/')) covers.set(track, result.thumb);
    }));
    if (missing.length && store.get('ui.now_playing', true) !== false) {
      publish(sessions.map((s) => ({ ...s, cover: covers.get(s.track) || s.cover })));
    }
  };
  const poll = async () => {
    try {
      if (conn.state !== 'open' || store.get('ui.now_playing', true) === false) reset();
      else if (!document.hidden) await readSessions();
    } catch { /* connection closed: try again */ }
    setTimeout(poll, 1500);
  };
  poll();
}
