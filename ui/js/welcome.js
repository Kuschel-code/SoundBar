// First-start welcome screen: a water button (a drop falls onto it, a wave spreads across the window),
// then the choice of console design A/B/C and a few looks (theme, accent color).
// The choice is written to ui.console_design / ui.theme / ui.accent; ui.welcome_done keeps it from coming back.

import { h, icons } from './dom.js';
import { t, enumLabel } from './i18n.js';
import { enableDrag, windowButtons } from './winchrome.js';

const DESIGNS = [
  { key: 'strips', desc: 'ui.welcome.strips_desc' },
  { key: 'matrix', desc: 'ui.welcome.matrix_desc' },
  { key: 'focus', desc: 'ui.welcome.focus_desc' },
];
const ACCENTS = ['#7FA7E8', '#5CC0B8', '#8FD16B', '#E0B050', '#E5865B', '#E27A9C', '#B28CE8', '#9AA3AE'];
const THEMES = ['dark', 'light', 'contrast'];

let shown = false;

const reduced = (store) => window.matchMedia('(prefers-reduced-motion: reduce)').matches || store.get('ui.animations', true) === false;
const wait = (ms) => new Promise((r) => setTimeout(r, ms));

// ─── Little drawings of the three designs ────────────────────────────────────

function previewStrips() {
  const bars = [0.7, 0.45, 0.82, 0.3, 0.6];
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    bars.map((v, i) => h('g', null,
      h('rect', { x: 10 + i * 17, y: 10, width: 5, height: 56, rx: 2.5, class: 'sb-pv-track' }),
      h('rect', { x: 10 + i * 17, y: 10 + 56 * (1 - v), width: 5, height: 56 * v, rx: 2.5, class: 'sb-pv-fill' }),
      h('rect', { x: 7 + i * 17, y: 8 + 56 * (1 - v), width: 11, height: 5, rx: 1.5, class: 'sb-pv-knob' }))),
    h('rect', { x: 97, y: 10, width: 13, height: 56, rx: 3, class: 'sb-pv-bus' }));
}

function previewMatrix() {
  const fills = [[1, 0, 0.5, 0], [0, 1, 0, 0.7], [0.4, 0, 1, 0], [0, 0.6, 0, 1]];
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    fills.flatMap((row, r) => row.map((v, c) =>
      h('rect', { x: 14 + c * 24, y: 10 + r * 16, width: 20, height: 12, rx: 3, class: v ? 'sb-pv-fill' : 'sb-pv-track', opacity: v ? 0.35 + v * 0.65 : 1 }))));
}

function previewFocus() {
  return h('svg', { viewBox: '0 0 120 76', 'aria-hidden': 'true', class: 'sb-pv' },
    h('rect', { x: 1, y: 1, width: 118, height: 74, rx: 4, class: 'sb-pv-frame' }),
    h('rect', { x: 10, y: 10, width: 46, height: 56, rx: 4, class: 'sb-pv-bus' }),
    h('rect', { x: 29, y: 16, width: 8, height: 44, rx: 4, class: 'sb-pv-track' }),
    h('rect', { x: 29, y: 30, width: 8, height: 30, rx: 4, class: 'sb-pv-fill' }),
    h('rect', { x: 25, y: 28, width: 16, height: 6, rx: 2, class: 'sb-pv-knob' }),
    [0, 1, 2, 3].map((i) => h('rect', { x: 66, y: 10 + i * 15, width: 44, height: 11, rx: 3, class: i === 1 ? 'sb-pv-fill' : 'sb-pv-track', opacity: i === 1 ? 0.7 : 1 })));
}

const PREVIEWS = { strips: previewStrips, matrix: previewMatrix, focus: previewFocus };

// ─── The water button ────────────────────────────────────────────────────────

function dropSvg() {
  return h('svg', { class: 'sb-drop', viewBox: '0 0 24 34', width: 24, height: 34, 'aria-hidden': 'true' },
    h('path', { d: 'M12 1 C12 1 3 14 3 22 a9 9 0 0 0 18 0 C21 14 12 1 12 1 Z', fill: 'currentColor' }),
    h('path', { d: 'M8 21 a4.5 4.5 0 0 0 3.5 4.4', fill: 'none', stroke: 'rgba(255,255,255,.55)', 'stroke-width': 1.6, 'stroke-linecap': 'round' }));
}

// Waves that run across the whole window from the middle of the button.
function wave(overlay, button) {
  const r = button.getBoundingClientRect();
  const o = overlay.getBoundingClientRect();
  const cx = r.left + r.width / 2 - o.left;
  const cy = r.top + r.height / 2 - o.top;
  const reach = Math.hypot(Math.max(cx, o.width - cx), Math.max(cy, o.height - cy));
  const rings = [];
  for (let i = 0; i < 5; i++) {
    const ring = h('div', { class: 'sb-wave', style: { left: cx + 'px', top: cy + 'px', '--to': String((reach * 2.1) / 160), '--delay': i * 170 + 'ms' } });
    overlay.append(ring);
    rings.push(ring);
  }
  setTimeout(() => rings.forEach((x) => x.remove()), 2600);
}

function intro(ctx, overlay, next) {
  const { store } = ctx;
  const ripples = [0, 1, 2].map((i) => h('span', { class: 'sb-ripple', style: { '--delay': i * 1.25 + 's' } }));
  const label = h('span', { class: 'sb-drop-label' }, t('ui.welcome.begin'));
  const button = h('button', { type: 'button', class: 'sb-drop-btn' }, label);
  const drop = dropSvg();
  const stage = h('div', { class: 'sb-drop-stage' }, ripples, button, drop);
  let busy = false;
  button.addEventListener('click', async () => {
    if (busy) return;
    busy = true;
    button.disabled = true;
    stage.classList.add('is-pressed');
    if (reduced(store)) { next(); return; }
    stage.classList.add('is-falling');
    await wait(560);
    stage.classList.add('is-impact');
    wave(overlay, button);
    await wait(1250);
    next();
  });
  const root = h('div', { class: 'sb-welcome-step sb-welcome-intro' },
    h('div', { class: 'sb-welcome-logo' }, icons.logo(), h('span', null, 'SoundBar')),
    h('h1', null, t('ui.welcome.title')),
    h('p', { class: 'sb-welcome-sub' }, t('ui.welcome.tagline')),
    stage);
  queueMicrotask(() => button.focus({ preventScroll: true }));
  return root;
}

// ─── Design and looks ────────────────────────────────────────────────────────

function designStep(ctx, choice, next) {
  const group = h('div', { class: 'sb-design-cards', role: 'radiogroup', 'aria-label': t('ui.welcome.design_title') });
  DESIGNS.forEach((d, i) => {
    const input = h('input', { type: 'radio', name: 'sb-design', value: d.key, class: 'sb-vis-hidden' });
    input.checked = choice.design === d.key;
    input.addEventListener('change', () => { choice.design = d.key; });
    group.append(h('label', { class: 'sb-design-card', style: { '--i': String(i) } }, input,
      h('div', { class: 'sb-design-art' }, PREVIEWS[d.key]()),
      h('div', { class: 'sb-design-name' }, enumLabel('ui.console_design', d.key)),
      h('div', { class: 'sb-design-desc' }, t(d.desc))));
  });
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: next }, t('ui.welcome.next'));
  return h('div', { class: 'sb-welcome-step' },
    h('h2', null, t('ui.welcome.design_title')),
    h('p', { class: 'sb-welcome-sub' }, t('ui.welcome.design_hint')),
    group, go);
}

function lookStep(ctx, choice, finish) {
  const { store } = ctx;
  const themes = h('div', { class: 'sb-chips', role: 'radiogroup', 'aria-label': t('ui.settings.theme') },
    THEMES.map((th) => {
      const b = h('button', { type: 'button', class: 'sb-chip', role: 'radio', 'aria-checked': String(choice.theme === th), onclick: () => {
        choice.theme = th;
        store.set('ui.theme', th);  // live: the whole screen changes with it
        for (const x of themes.children) x.setAttribute('aria-checked', String(x === b));
      } }, enumLabel('ui.theme', th));
      return b;
    }));
  const swatches = h('div', { class: 'sb-swatches', role: 'radiogroup', 'aria-label': t('ui.settings.accent_color') },
    ACCENTS.map((c) => {
      const b = h('button', { type: 'button', class: 'sb-swatch', role: 'radio', 'aria-label': c, 'aria-checked': String(choice.accent.toLowerCase() === c.toLowerCase()),
        style: { '--c': c }, onclick: () => {
          choice.accent = c;
          store.set('ui.accent', c);
          for (const x of swatches.children) x.setAttribute('aria-checked', String(x === b));
        } });
      return b;
    }));
  const go = h('button', { type: 'button', class: 'sb-welcome-btn', onclick: finish }, t('ui.welcome.finish'));
  return h('div', { class: 'sb-welcome-step' },
    h('h2', null, t('ui.welcome.look_title')),
    h('div', { class: 'sb-look' },
      h('div', { class: 'sb-look-row' }, h('div', { class: 'sb-set-label' }, t('ui.settings.theme')), themes),
      h('div', { class: 'sb-look-row' }, h('div', { class: 'sb-set-label' }, t('ui.settings.accent_color')), swatches)),
    go);
}

// ─── Entry ───────────────────────────────────────────────────────────────────

export function showWelcome(ctx, done) {
  if (shown) return;
  shown = true;
  const { store } = ctx;
  const choice = { design: store.get('ui.console_design', 'strips'), theme: store.get('ui.theme', 'dark'), accent: store.get('ui.accent', '#7FA7E8') || '#7FA7E8' };
  const dots = h('div', { class: 'sb-welcome-dots', 'aria-hidden': 'true' }, [0, 1, 2].map(() => h('span')));
  const body = h('div', { class: 'sb-welcome-body' });
  const top = h('div', { class: 'sb-welcome-top' });
  enableDrag(top);
  const buttons = windowButtons();
  if (buttons) top.append(buttons);
  const overlay = h('div', { class: 'sb-welcome', role: 'dialog', 'aria-modal': 'true', 'aria-label': t('ui.welcome.title') }, h('div', { class: 'sb-welcome-bg' }), top, body, dots);
  document.body.append(overlay);

  let step = 0;
  const steps = [
    () => intro(ctx, overlay, () => go(1)),
    () => designStep(ctx, choice, () => go(2)),
    () => lookStep(ctx, choice, finish),
  ];
  const go = (n) => {
    step = n;
    body.replaceChildren(steps[n]());
    [...dots.children].forEach((d, i) => d.classList.toggle('on', i === n));
    overlay.dataset.step = String(n);
    const focus = body.querySelector('input:checked, .sb-chip, .sb-welcome-btn');
    if (n > 0 && focus) focus.focus({ preventScroll: true });
  };
  const finish = async () => {
    store.set('ui.console_design', choice.design);
    store.set('ui.welcome_done', true);
    done();
    if (!reduced(store)) {
      overlay.classList.add('is-leaving');
      await wait(650);
    }
    overlay.remove();
  };
  go(0);
}
