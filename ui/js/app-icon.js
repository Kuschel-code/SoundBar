import { h } from './dom.js';

const icons = new WeakMap();

function brandIcon(brand) {
  const svg = (...children) => h('svg', { viewBox: '0 0 24 24', 'aria-hidden': 'true' }, children);
  if (brand === 'YouTube') return svg(
    h('rect', { x: 1, y: 4, width: 22, height: 16, rx: 5, fill: '#ff0033' }),
    h('path', { d: 'M10 8l6 4-6 4z', fill: 'white' }));
  if (brand === 'Spotify') return svg(
    h('circle', { cx: 12, cy: 12, r: 11, fill: '#1ed760' }),
    h('path', { d: 'M6 9c4.2-1.3 8.5-.7 12 1.4M6.9 12.2c3.5-.9 6.8-.5 9.8 1.3M7.8 15.1c2.8-.6 5.3-.3 7.6.9',
      fill: 'none', stroke: '#101513', 'stroke-width': 1.6, 'stroke-linecap': 'round' }));
  return svg(h('ellipse', { cx: 12, cy: 12, rx: 7.8, ry: 9.4, fill: 'none', stroke: '#fa244d', 'stroke-width': 3.6 }));
}

export function appBrand(device, name, mediaApp = '') {
  if (!device.startsWith('app:')) return '';
  const identity = `${device.slice(4)} ${name} ${mediaApp}`;
  if (/\byoutube\b/i.test(identity)) return 'YouTube';
  if (/\bspotify\b/i.test(identity)) return 'Spotify';
  if (/\bopera(?:gx)?\b/i.test(identity)) return 'Opera';
  return '';
}

export function trackAppIcon(conn) {
  const el = h('span', { class: 'sb-track-app', hidden: true });
  if (!icons.has(conn)) icons.set(conn, new Map());
  const cache = icons.get(conn);
  let identity = '';

  const update = (id, info, mediaApp) => {
    const app = id.startsWith('app:');
    const name = info?.name?.replace(/\s*\(App\)$/i, '') || id.slice(4).replace(/\.exe$/i, '');
    const brand = appBrand(id, name, mediaApp);
    const running = info?.bus === 'running';
    const key = app ? `${id}:${name}:${brand}:${running}` : '';
    if (identity === key) return;
    identity = key;
    el.hidden = !app;
    el.replaceChildren();
    if (!app) return;
    el.title = brand || name;
    el.setAttribute('role', 'img');
    el.setAttribute('aria-label', el.title);
    el.append(brand ? brandIcon(brand) : h('span', null, Array.from(name.trim())[0]?.toUpperCase() || '•'));

    if (!running) cache.delete(id);
    if (!running || brand === 'YouTube') return;
    if (!cache.has(id)) {
      cache.set(id, conn.request('app_icon', { device: id }).then((reply) => {
        return reply.icon?.startsWith('data:image/png;base64,') ? reply.icon : '';
      }));
    }
    cache.get(id).then((src) => {
      if (!src || key !== identity) return;
      const image = h('img', { alt: '', draggable: 'false' });
      image.addEventListener('load', () => { if (key === identity) el.replaceChildren(image); });
      image.src = src;
    });
  };
  return { el, update };
}
