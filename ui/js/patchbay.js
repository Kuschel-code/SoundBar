// Cables of the patchbay console: one cable for every route from an input row to an output. A cable is drawn between
// the two dots and the level of the input runs through it. Click a cable to pick it: one remove button then shows at
// the click, and Delete does the same. Only one cable is picked at a time, so crossing cables never pile up buttons.
// A new cable is made by dragging from the dot of an input to the dot of an output (or by clicking one dot, then the other).

import { h } from './dom.js';

const NS = 'http://www.w3.org/2000/svg';

export const routeKey = (strip, bus) => `strip[${strip}].route[${bus}]`;

// Bezier from (x1, y1) to (x2, y2) that leaves and arrives horizontally.
export function cablePath(x1, y1, x2, y2) {
  const dx = Math.max(36, Math.abs(x2 - x1) * 0.5);
  return `M${x1.toFixed(1)} ${y1.toFixed(1)}C${(x1 + dx).toFixed(1)} ${y1.toFixed(1)} ${(x2 - dx).toFixed(1)} ${y2.toFixed(1)} ${x2.toFixed(1)} ${y2.toFixed(1)}`;
}

// Point on that curve at t (0 … 1); the remove buttons sit near the output so they do not pile up in the middle.
export function cablePoint(x1, y1, x2, y2, t) {
  const dx = Math.max(36, Math.abs(x2 - x1) * 0.5), u = 1 - t;
  const mix = (a, b, c, d) => u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * c + t * t * t * d;
  return { x: mix(x1, x1 + dx, x2 - dx, x2), y: mix(y1, y1, y2, y2) };
}

// Level (dB) → 0 … 1 like the meters (−60 … +6 dB).
export const levelPos = (db) => Math.max(0, Math.min(1, (db + 60) / 66));

export function cableLayer(scope, { root, store, hub, strips, buses, nameOf, label }) {
  const svg = document.createElementNS(NS, 'svg');
  svg.setAttribute('class', 'sb-cables');
  svg.setAttribute('aria-hidden', 'true');
  const drag = document.createElementNS(NS, 'path');
  drag.setAttribute('class', 'sb-cable sb-cable-drag');
  drag.setAttribute('hidden', '');
  svg.append(drag);
  const el = h('div', { class: 'sb-cable-layer' }, svg);
  const cables = new Map();  // route key → { path, hit, key, strip, bus }
  const x = h('button', { type: 'button', class: 'sb-cable-x', hidden: true, onclick: () => removePicked() }, '×');
  el.append(x);
  const level = new Map();   // strip index → 0 … 1
  const jack = (kind, index) => root.querySelector(`.sb-jack[data-kind="${kind}"][data-index="${index}"]`);
  const where = (node) => {
    const a = node.getBoundingClientRect(), b = root.getBoundingClientRect();
    return { x: a.left + a.width / 2 - b.left, y: a.top + a.height / 2 - b.top };
  };

  let chosen = null, peeked = null, picked = null;
  const lit = (c) => c === peeked || c === picked || (chosen && (chosen.kind === 'strip' ? c.strip.index === chosen.index : c.bus.index === chosen.index));
  const light = (c) => {
    const on = lit(c);
    c.path.classList.toggle('on', on);
    if (on) { svg.append(c.path); if (c.hit !== document.activeElement) svg.append(c.hit); }  // highlighted cables are drawn on top
  };
  const mark = (c, on) => { peeked = on ? c : (peeked === c ? null : peeked); for (const x of cables.values()) light(x); };

  const unpick = () => { if (!picked) return; picked = null; x.hidden = true; for (const c of cables.values()) light(c); };
  const pick = (c, at) => {
    picked = c;
    const name = `${nameOf('strip', c.strip)} → ${nameOf('bus', c.bus)}`;
    x.setAttribute('aria-label', `${label}: ${name}`);
    x.title = name;
    x.style.left = `${at.x.toFixed(1)}px`;
    x.style.top = `${at.y.toFixed(1)}px`;
    x.hidden = false;
    for (const k of cables.values()) light(k);
  };
  const removePicked = () => { const c = picked; unpick(); if (c) store.set(c.key, false); };

  const paint = (strip) => {
    const v = level.get(strip) ?? 0;
    for (const c of cables.values()) if (c.strip.index === strip) {
      c.path.style.strokeWidth = (2 + v * 3).toFixed(1);
      c.path.style.opacity = (0.65 + v * 0.35).toFixed(2);
    }
  };

  const redraw = () => {
    svg.setAttribute('width', String(root.clientWidth));
    svg.setAttribute('height', String(root.clientHeight));
    const seen = new Set();
    for (const s of strips) for (const b of buses) {
      const key = routeKey(s.index, b.index);
      if (!store.get(key, false)) continue;
      const from = jack('strip', s.index), to = jack('bus', b.index);
      if (!from || !to) continue;
      const a = where(from), z = where(to);
      seen.add(key);
      let c = cables.get(key);
      if (!c) {
        const path = document.createElementNS(NS, 'path');
        path.setAttribute('class', 'sb-cable');
        svg.insertBefore(path, drag);
        // A wide, invisible twin of the cable is the click target, so a thin cable is easy to hit.
        const hit = document.createElementNS(NS, 'path');
        hit.setAttribute('class', 'sb-cable-hit');
        svg.insertBefore(hit, drag);
        c = { path, hit, key, strip: s, bus: b };
        // Keyboard: Tab reaches a cable, Enter picks it (shows the button), Delete removes it at once.
        hit.setAttribute('tabindex', '0');
        hit.setAttribute('role', 'button');
        hit.addEventListener('focus', () => mark(c, true));
        hit.addEventListener('blur', () => mark(c, false));
        hit.addEventListener('keydown', (e) => {
          if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); e.stopPropagation(); unpick(); store.set(c.key, false); }
          else if (e.key === 'Enter' || e.key === ' ') {
            e.preventDefault();
            pick(c, cablePoint(...c.ends, 0.5));
            x.focus();
          }
        });
        hit.addEventListener('pointerenter', () => mark(c, true));
        hit.addEventListener('pointerleave', () => mark(c, false));
        hit.addEventListener('click', (e) => {
          e.stopPropagation();
          const r = root.getBoundingClientRect();
          pick(c, { x: e.clientX - r.left, y: e.clientY - r.top });
        });
        cables.set(key, c);
        paint(s.index);
        light(c);
      }
      const d = cablePath(a.x, a.y, z.x, z.y);
      c.path.setAttribute('d', d);
      c.hit.setAttribute('d', d);
      c.hit.setAttribute('aria-label', `${label}: ${nameOf('strip', s)} → ${nameOf('bus', b)}`);
      c.ends = [a.x, a.y, z.x, z.y];
    }
    for (const [key, c] of cables) if (!seen.has(key)) { if (c === picked) unpick(); c.path.remove(); c.hit.remove(); cables.delete(key); }
  };

  for (const s of strips) {
    scope.add(hub.add('strip', s.index, 0, { update(db) { level.set(s.index, levelPos(db)); paint(s.index); } }));
    for (const b of buses) scope.add(store.watch(routeKey(s.index, b.index), redraw));
  }
  const observer = new ResizeObserver(() => redraw());
  observer.observe(root);
  for (const column of root.children) observer.observe(column);
  scope.add(() => observer.disconnect());

  // Connect: drag from a dot to a dot of the other side, or click one dot and then the other.
  let armed = null, hot = null;
  const side = (node) => node?.closest?.('.sb-jack') || null;
  const connect = (a, b) => {
    if (!a || !b || a.dataset.kind === b.dataset.kind) return;
    const [strip, bus] = a.dataset.kind === 'strip' ? [a, b] : [b, a];
    store.set(routeKey(strip.dataset.index, bus.dataset.index), true);
  };
  const clearHot = () => { hot?.classList.remove('hot'); hot = null; };
  const disarm = () => { armed?.classList.remove('armed'); armed = null; };
  root.addEventListener('pointerdown', (event) => {
    const from = side(event.target);
    if (!from || event.button !== 0) return;
    const start = where(from);
    let moved = false;
    const move = (e) => {
      const b = root.getBoundingClientRect();
      const x = e.clientX - b.left, y = e.clientY - b.top;
      if (!moved && Math.hypot(x - start.x, y - start.y) < 5) return;
      moved = true;
      drag.removeAttribute('hidden');
      const toRight = from.dataset.kind === 'strip';
      drag.setAttribute('d', toRight ? cablePath(start.x, start.y, x, y) : cablePath(x, y, start.x, start.y));
      const over = side(document.elementFromPoint(e.clientX, e.clientY));
      const ok = over && over.dataset.kind !== from.dataset.kind ? over : null;
      if (ok !== hot) { clearHot(); hot = ok; hot?.classList.add('hot'); }
    };
    const up = () => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', up);
      drag.setAttribute('hidden', '');
      if (moved) {
        const target = hot;
        clearHot();
        connect(from, target);
        // The click that follows a drag must not arm the dot.
        const swallow = (e) => e.stopImmediatePropagation();
        from.addEventListener('click', swallow, { capture: true });
        setTimeout(() => from.removeEventListener('click', swallow, { capture: true }), 0);
      }
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', up);
  });
  root.addEventListener('click', (event) => {
    const dot = side(event.target);
    if (!dot) return;
    if (!armed) { armed = dot; dot.classList.add('armed'); return; }
    if (armed === dot) { disarm(); return; }
    if (armed.dataset.kind === dot.dataset.kind) { disarm(); armed = dot; dot.classList.add('armed'); return; }
    connect(armed, dot);
    disarm();
  });
  const keys = (e) => {
    if (e.key === 'Escape') { disarm(); unpick(); }
    else if ((e.key === 'Delete' || e.key === 'Backspace') && picked) { e.preventDefault(); removePicked(); }
  };
  document.addEventListener('keydown', keys);
  scope.add(() => document.removeEventListener('keydown', keys));
  // A click anywhere else drops the pick.
  const away = (e) => { if (picked && !x.contains(e.target)) unpick(); };
  document.addEventListener('click', away);
  scope.add(() => document.removeEventListener('click', away));

  // The selected track (kind, index): its cables are highlighted and show their remove buttons.
  const select = (sel) => { chosen = sel; for (const c of cables.values()) light(c); };
  return { el, redraw, select };
}
