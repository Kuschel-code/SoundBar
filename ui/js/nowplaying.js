// "Now playing" in the bottom left: cover, title, artist and a progress line for whatever plays on this PC
// (Spotify, YouTube in the browser, players). Fades in when something plays and slowly out when nothing does.

import { h } from './dom.js';

let instance = null;
const listeners = new Set();
let latest = { playing: false };

// What plays on this PC right now (the same information the bottom-left widget shows); tracks use it for their picture.
export function onMedia(fn) {
  listeners.add(fn);
  fn(latest);
  return () => listeners.delete(fn);
}

export function nowPlaying(ctx) {
  if (instance) return instance.el;
  const { conn, store } = ctx;
  const cover = h('img', { class: 'sb-np-cover', alt: '', draggable: 'false' });
  const title = h('div', { class: 'sb-np-title sb-ellipsis' });
  const artist = h('div', { class: 'sb-np-artist sb-ellipsis' });
  const fill = h('i');
  const el = h('div', { class: 'sb-np', 'aria-hidden': 'true' },
    cover, h('div', { class: 'sb-np-text' }, title, artist), h('div', { class: 'sb-np-bar' }, fill));

  let track = '';
  let haveCover = false;
  let base = { position: 0, duration: 0, at: performance.now(), playing: false };

  const show = (on) => {
    el.classList.toggle('on', on);
    el.setAttribute('aria-hidden', on ? 'false' : 'true');
  };

  const draw = () => {
    if (!base.playing || base.duration <= 0) { if (base.duration <= 0) fill.style.width = '0'; return; }
    const pos = Math.min(base.duration, base.position + (performance.now() - base.at) / 1000);
    fill.style.setProperty('--p', String(pos / base.duration));
  };

  const poll = async () => {
    try {
      if (conn.state === 'open' && !document.hidden) {
        if (store.get('ui.now_playing', true) === false) {
          show(false);
        } else {
          const r = await conn.request('now_playing', { thumb: !haveCover });
          if (r.ok && r.available) {
            if (r.track !== track) { track = r.track; haveCover = false; cover.removeAttribute('src'); cover.classList.remove('has'); }
            title.textContent = r.title || '';
            artist.textContent = r.artist || '';
            title.title = [r.title, r.artist].filter(Boolean).join(' – ');
            if (r.thumb) { cover.src = r.thumb; cover.classList.add('has'); haveCover = true; }
            base = { position: r.position, duration: r.duration, at: performance.now(), playing: r.playing };
            show(!!r.playing && !!(r.title || r.artist));
            latest = { playing: !!r.playing && !!(r.title || r.artist), title: r.title || '', artist: r.artist || '', app: String(r.app || ''), cover: cover.classList.contains('has') ? cover.src : '' };
            for (const fn of listeners) fn(latest);
          } else {
            show(false);
            if (latest.playing) { latest = { playing: false }; for (const fn of listeners) fn(latest); }
          }
        }
      }
    } catch { /* connection closed: try again */ }
    setTimeout(poll, 1500);
  };
  poll();
  setInterval(draw, 250);
  instance = { el };
  return el;
}
