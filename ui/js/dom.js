// Tiny DOM helpers – no framework.

const SVG_TAGS = new Set(['svg', 'path', 'rect', 'circle', 'ellipse', 'line', 'g', 'defs', 'linearGradient', 'radialGradient', 'stop', 'text', 'polyline']);

export function h(tag, props, ...children) {
  const el = document.createElementNS(SVG_TAGS.has(tag) ? 'http://www.w3.org/2000/svg' : 'http://www.w3.org/1999/xhtml', tag);
  if (props) {
    for (const [k, v] of Object.entries(props)) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') el.setAttribute('class', v);
      else if (k === 'style' && typeof v === 'object') for (const [sk, sv] of Object.entries(v)) { if (sk.startsWith('--')) el.style.setProperty(sk, sv); else el.style[sk] = sv; }
      else if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2).toLowerCase(), v);
      else if (k === 'text') el.textContent = v;
      else if (k in el && typeof v !== 'string' && el.namespaceURI === 'http://www.w3.org/1999/xhtml') el[k] = v;
      else el.setAttribute(k, v === true ? '' : String(v));
    }
  }
  for (const c of children.flat(Infinity)) {
    if (c === null || c === undefined || c === false) continue;
    el.append(c instanceof Node ? c : document.createTextNode(String(c)));
  }
  return el;
}

export function clear(el) {
  while (el.firstChild) el.firstChild.remove();
  return el;
}

// Cleanup registry for views: functions run when the view is replaced.
export class Scope {
  constructor() { this.fns = []; }
  add(fn) { if (typeof fn === 'function') this.fns.push(fn); return fn; }
  dispose() { for (const fn of this.fns.splice(0)) { try { fn(); } catch { /* ignore */ } } }
}

export const icons = {
  logo: () => h('svg', { width: 18, height: 18, viewBox: '0 0 18 18', 'aria-hidden': 'true' },
    h('rect', { x: 2, y: 8, width: 3, height: 8, rx: 0.5, fill: 'currentColor' }),
    h('rect', { x: 7.5, y: 3, width: 3, height: 13, rx: 0.5, fill: 'currentColor' }),
    h('rect', { x: 13, y: 6, width: 3, height: 10, rx: 0.5, fill: 'currentColor' })),
  minimize: () => h('svg', { width: 10, height: 10, viewBox: '0 0 10 10', 'aria-hidden': 'true' },
    h('path', { d: 'M0 5.5h10', stroke: 'currentColor', 'stroke-width': 1 })),
  close: () => h('svg', { width: 10, height: 10, viewBox: '0 0 10 10', 'aria-hidden': 'true' },
    h('path', { d: 'M0.5 0.5l9 9M9.5 0.5l-9 9', stroke: 'currentColor', 'stroke-width': 1 })),
};
