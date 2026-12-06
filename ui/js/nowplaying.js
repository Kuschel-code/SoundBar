// What plays on this PC (Spotify, YouTube in the browser, players): cover, title, artist and position. The tracks of the
// console show it next to the track that is fed from that program. Polled once every 1.5 s while the window is visible.

const listeners = new Set();
let latest = { playing: false };
let started = false;

// Calls fn(info) now and whenever the information changes; info = { playing, title, artist, app, cover, position, duration, at }.
export function onMedia(fn) {
  listeners.add(fn);
  fn(latest);
  return () => listeners.delete(fn);
}

// Position in seconds right now (the engine reports it once per poll; it runs on from there).
export function mediaPosition(m) {
  if (!m.playing || !(m.duration > 0)) return 0;
  return Math.min(m.duration, m.position + (performance.now() - m.at) / 1000);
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
          if (latest.playing) publish({ playing: false });
        } else {
          const r = await conn.request('now_playing', { thumb: !cover });
          if (r.ok && r.available && r.playing && (r.title || r.artist)) {
            if (r.track !== track) { track = r.track; cover = ''; }
            if (r.thumb) cover = r.thumb;
            publish({ playing: true, title: r.title || '', artist: r.artist || '', app: String(r.app || ''), cover,
              position: r.position || 0, duration: r.duration || 0, at: performance.now() });
          } else if (latest.playing) {
            publish({ playing: false });
          }
        }
      }
    } catch { /* connection closed: try again */ }
    setTimeout(poll, 1500);
  };
  poll();
}
