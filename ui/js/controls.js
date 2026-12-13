// Console controls: fader, level bar, meter, toggle button. Control rules (architecture.md 10):
// double-click = default, right-click = exact input, wheel = step, Shift + wheel = fine, keyboard via range input.

import { h } from './dom.js';
import { t, paramLabel } from './i18n.js';

// Fader travel: −60 … −20 dB on the lower half, −20 … +12 dB on the upper half (0 dB at about 81 %).
export function dbToPos(db, min = -60, max = 12) {
  if (db <= min) return 0;
  if (db <= -20) return ((db - min) / (-20 - min)) * 0.5;
  return Math.min(1, 0.5 + ((db + 20) / (max + 20)) * 0.5);
}
export function posToDb(p, min = -60, max = 12) {
  if (p <= 0) return min;
  if (p <= 0.5) return min + (p / 0.5) * (-20 - min);
  return -20 + ((p - 0.5) / 0.5) * (max + 20);
}
export const fmtDb = (db, dec = 1) => (db <= -144 ? '−∞' : (db < 0 ? '−' : db > 0 ? '+' : '') + Math.abs(db).toFixed(dec));

function editValue(anchor, value, onCommit) {
  const input = h('input', { class: 'sb-edit sb-mono', type: 'text', value: String(value), 'aria-label': t('ui.console.enter_value') });
  const done = (commit) => {
    if (commit) {
      const v = parseFloat(input.value.replace(',', '.').replace('−', '-'));
      if (Number.isFinite(v)) onCommit(v);
    }
    input.remove();
  };
  input.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') done(true);
    else if (e.key === 'Escape') done(false);
  });
  input.addEventListener('blur', () => done(true));
  anchor.append(input);
  input.focus();
  input.select();
}

// Vertical fader bound to a store key (dB).
export function fader(store, key, { min = -60, max = 12, def = 0, label = paramLabel(key), height = 180 } = {}) {
  const cap = h('div', { class: 'sb-fader-cap' });
  const input = h('input', {
    class: 'sb-fader-in', 'data-focus': key, type: 'range', min: 0, max: 1000, step: 1, 'aria-label': label,
    title: `${label} · ${t('ui.console.hint_default')} · ${t('ui.console.hint_value')}`,
  });
  const valueEl = h('div', { class: 'sb-mono sb-fader-val' });
  const el = h('div', { class: 'sb-fader', style: { height: height + 'px' } },
    h('div', { class: 'sb-fader-track' }),
    h('div', { class: 'sb-zero', style: { bottom: `calc(6px + ${dbToPos(0, min, max)} * (100% - 12px))` } }),
    input, cap);
  const show = (db) => {
    const p = dbToPos(db, min, max);
    cap.style.bottom = `calc(${p} * (100% - 12px))`;
    input.value = String(Math.round(p * 1000));
    input.setAttribute('aria-valuetext', fmtDb(db) + ' dB');
    valueEl.textContent = fmtDb(db);
  };
  const setDb = (db) => store.set(key, Math.round(Math.max(-144, Math.min(48, db)) * 10) / 10);
  input.addEventListener('input', () => store.setLive(key, Math.round(posToDb(Number(input.value) / 1000, min, max) * 10) / 10));
  input.addEventListener('dblclick', () => setDb(def));
  input.addEventListener('contextmenu', (e) => {
    e.preventDefault();
    editValue(el, store.get(key, def), setDb);
  });
  input.addEventListener('wheel', (e) => {
    e.preventDefault();
    const step = e.shiftKey ? 0.1 : 1;
    setDb(store.get(key, def) + (e.deltaY < 0 ? step : -step));
  }, { passive: false });
  const unwatch = store.watch(key, (v) => show(Number(v)));
  return { el, valueEl, dispose: unwatch };
}

// Horizontal level bar (pan, sends, matrix level).
export function levelBar(store, key, { min = -60, max = 12, def = 0, label = paramLabel(key), unit = 'dB', dec = 1 } = {}) {
  const fill = h('div', { class: 'sb-bar-fill' });
  const val = h('span', { class: 'sb-mono' });
  const input = h('input', { class: 'sb-bar-in', 'data-focus': key, type: 'range', min, max, step: 0.1, 'aria-label': label });
  const el = h('div', { class: 'sb-bar' }, fill, h('div', { class: 'sb-bar-row' }, h('span', { class: 'sb-ellipsis' }, label), val), input);
  const show = (v) => {
    fill.style.width = (((v - min) / (max - min)) * 100).toFixed(1) + '%';
    val.textContent = (unit === 'dB' ? fmtDb(v, dec) : Number(v).toFixed(dec)) + (unit ? ' ' + unit : '');
    input.value = String(v);
    input.setAttribute('aria-valuetext', val.textContent);
  };
  input.addEventListener('input', () => store.setLive(key, Number(input.value)));
  input.addEventListener('dblclick', () => store.set(key, def));
  input.addEventListener('contextmenu', (e) => {
    e.preventDefault();
    editValue(el, store.get(key, def), (v) => store.set(key, v));
  });
  const unwatch = store.watch(key, (v) => show(Number(v)));
  return { el, dispose: unwatch };
}

// Toggle button bound to a boolean key.
export function toggle(store, key, text, { cls = '', title = paramLabel(key) } = {}) {
  const b = h('button', { type: 'button', class: 'sb-tg ' + cls, title, 'aria-label': title, 'aria-pressed': 'false' }, text);
  b.addEventListener('click', () => store.set(key, !store.get(key, false)));
  const unwatch = store.watch(key, (v) => b.setAttribute('aria-pressed', v ? 'true' : 'false'));
  return { el: b, dispose: unwatch };
}

// Vertical meter with peak hold; level in dBFS from the engine's meters op.
export function meter() {
  const fill = h('div', { class: 'sb-meter-fill' });
  const peak = h('div', { class: 'sb-peak' });
  const el = h('div', { class: 'sb-meter', 'aria-hidden': 'true' }, fill, peak);
  let held = -144, heldAt = 0;
  const toPos = (db) => Math.max(0, Math.min(1, (db + 60) / 66));  // −60 … +6 dB
  return {
    el,
    update(db, now = performance.now()) {
      if (db >= held || now - heldAt > 1500) {
        held = db;
        heldAt = now;
      }
      fill.style.clipPath = `inset(${((1 - toPos(db)) * 100).toFixed(1)}% 0 0 0)`;
      peak.style.transform = `translateY(${(1 - toPos(held)) * 100}%)`;
      el.classList.toggle('sb-clipped', held >= 0);
    },
  };
}

// Horizontal fader (left → right) bound to a store key (dB); the cap sits on the level bar of a track.
export function hfader(store, key, { min = -60, max = 12, def = 0, label = paramLabel(key) } = {}) {
  const cap = h('div', { class: 'sb-hcap' });
  const input = h('input', {
    class: 'sb-hfader-in', 'data-focus': key, type: 'range', min: 0, max: 1000, step: 1, 'aria-label': label,
    title: `${label} · ${t('ui.console.hint_default')} · ${t('ui.console.hint_value')}`,
  });
  const valueEl = h('span', { class: 'sb-mono sb-hval' });
  const el = h('div', { class: 'sb-hfader' }, h('div', { class: 'sb-hzero', style: { left: (dbToPos(0, min, max) * 100).toFixed(1) + '%' } }), input, cap);
  const show = (db) => {
    const p = dbToPos(db, min, max);
    cap.style.left = `calc(${p} * (100% - 6px))`;
    input.value = String(Math.round(p * 1000));
    input.setAttribute('aria-valuetext', fmtDb(db) + ' dB');
    valueEl.textContent = fmtDb(db) + ' dB';
  };
  const setDb = (db) => store.set(key, Math.round(Math.max(-144, Math.min(48, db)) * 10) / 10);
  input.addEventListener('input', () => store.setLive(key, Math.round(posToDb(Number(input.value) / 1000, min, max) * 10) / 10));
  input.addEventListener('dblclick', () => setDb(def));
  input.addEventListener('contextmenu', (e) => { e.preventDefault(); editValue(el, store.get(key, def), setDb); });
  input.addEventListener('wheel', (e) => { e.preventDefault(); setDb(store.get(key, def) + (e.deltaY < 0 ? (e.shiftKey ? 0.1 : 1) : (e.shiftKey ? -0.1 : -1))); }, { passive: false });
  const unwatch = store.watch(key, (v) => show(Number(v)));
  return { el, valueEl, dispose: unwatch };
}

// Horizontal meter with peak hold: the level runs from left to right.
export function hmeter() {
  const fill = h('div', { class: 'sb-hmeter-fill' });
  const peak = h('div', { class: 'sb-hpeak' });
  const el = h('div', { class: 'sb-hmeter', 'aria-hidden': 'true' }, fill, peak);
  let held = -144, heldAt = 0;
  const toPos = (db) => Math.max(0, Math.min(1, (db + 60) / 66));
  return {
    el,
    update(db, now = performance.now()) {
      if (db >= held || now - heldAt > 1500) { held = db; heldAt = now; }
      fill.style.clipPath = `inset(0 ${((1 - toPos(db)) * 100).toFixed(1)}% 0 0)`;
      peak.style.left = `calc(${toPos(held)} * (100% - 2px))`;
      el.classList.toggle('sb-clipped', held >= 0);
    },
  };
}

// Rotary knob bound to a store key: a drawn knob with an invisible range input on top (keyboard, drag, wheel).
// Double click resets; the value shows below. Used for trim and pan on the channel strips.
export function knob(store, key, { min = -1, max = 1, def = 0, step = 0.01, label = paramLabel(key), name = '', fmt = (v) => String(v) } = {}) {
  const dial = h('div', { class: 'sb-knob-dial', 'aria-hidden': 'true' }, h('i'));
  const input = h('input', { class: 'sb-knob-in', 'data-focus': key, type: 'range', min, max, step, 'aria-label': label, title: label });
  const valueEl = h('span', { class: 'sb-mono sb-knob-val' });
  const el = h('div', { class: 'sb-knob' }, h('div', { class: 'sb-knob-body' }, dial, input), h('span', { class: 'sb-knob-name' }, name || label), valueEl);
  const show = (v) => {
    const n = Math.max(min, Math.min(max, Number(v)));
    dial.style.setProperty('--turn', `${-135 + ((n - min) / (max - min)) * 270}deg`);
    input.value = String(n);
    input.setAttribute('aria-valuetext', fmt(n));
    valueEl.textContent = fmt(n);
  };
  input.addEventListener('input', () => store.setLive(key, Number(input.value)));
  input.addEventListener('change', () => store.set(key, Number(input.value)));
  input.addEventListener('dblclick', () => store.set(key, def));
  input.addEventListener('wheel', (e) => {
    e.preventDefault();
    const n = Number(store.get(key, def)) + (e.deltaY < 0 ? step : -step) * (e.shiftKey ? 1 : 5);
    store.set(key, Math.round(Math.max(min, Math.min(max, n)) / step) * step);
  }, { passive: false });
  const unwatch = store.watch(key, show);
  return { el, dispose: unwatch };
}
