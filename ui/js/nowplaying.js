// What plays on this PC (Spotify, YouTube in the browser, players): cover, title, artist and position. The tracks of the
// console show it next to the track that is fed from that program. Polled once every 1.5 s while the window is visible.

const listeners = new Set();
let latest = null;
let started = false;

// Calls fn(info) now and whenever the media session changes. No usable session is represented by null.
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
    (exe === 'msedge' && tokens.includes('microsoftedge'));
}

export function startMedia(ctx) {
  if (started) return;
  started = true;
  const { conn, store } = ctx;
  let track = '';
  let cover = '';
  const publish = (m) => { latest = m; for (const fn of listeners) fn(latest); };
  const poll = async () => {
    try {
      if (conn.state === 'open' && !document.hidden) {
        if (store.get('ui.now_playing', true) === false) {
          if (latest) publish(null);
        } else {
          let r = await conn.request('now_playing', { thumb: !cover });
          const usable = (reply) => reply.ok && reply.available && (reply.active ?? reply.playing) && (reply.title || reply.artist);
          if (usable(r)) {
            if (r.track !== track && cover && r.has_thumb && !r.thumb) {
              const withCover = await conn.request('now_playing', { thumb: true });
              if (usable(withCover)) r = withCover;
            }
            if (r.track !== track) { track = r.track; cover = ''; }
            if (r.thumb) cover = r.thumb;
            publish({ playing: !!r.playing, title: r.title || '', artist: r.artist || '', app: String(r.app || ''), cover,
              position: r.position || 0, duration: r.duration || 0, at: performance.now() });
          } else if (latest) {
            publish(null);
          }
        }
      } else if (conn.state !== 'open' && latest) {
        publish(null);
      }
    } catch { /* connection closed: try again */ }
    setTimeout(poll, 1500);
  };
  poll();
}
