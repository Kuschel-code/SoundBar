// Window chrome for soundbar.exe: the window has no Windows title bar, so the interface drags it and
// provides minimize/close. Only active inside the SoundBar window (WebView2); a normal browser has its own.

import { h, icons } from './dom.js';
import { t } from './i18n.js';

export const host = () => window.chrome?.webview || null;
export const nativeHost = () => window.webkit?.messageHandlers?.soundbar || null;
export const hasFilePicker = () => !!(host() || nativeHost());

const pendingPaths = new Map();
function nativePick(kind) {
  const bridge = nativeHost();
  if (!bridge || pendingPaths.size) return Promise.resolve('');
  return new Promise((resolve) => {
    pendingPaths.set(kind, resolve);
    window.sbNativeResult = (type, path) => {
      const finish = pendingPaths.get(type);
      if (!finish || typeof path !== 'string') return;
      pendingPaths.delete(type);
      finish(path);
    };
    bridge.postMessage(`pick-${kind}`);
  });
}

// Mouse down on empty parts of `el` moves the window.
export function enableDrag(el) {
  const wv = host();
  if (!wv) return;
  el.addEventListener('mousedown', (e) => {
    if (e.button === 0 && !e.target.closest('a, button, input, select, textarea, label, [data-nodrag]')) {
      e.preventDefault();
      wv.postMessage('drag');
    }
  });
}

export function windowButtons() {
  const wv = host();
  if (!wv) return null;
  return h('div', { class: 'sb-winbtns', 'data-nodrag': '' },
    h('button', { type: 'button', class: 'sb-winbtn', title: t('ui.action.minimize'), 'aria-label': t('ui.action.minimize'), onclick: () => wv.postMessage('minimize') }, icons.minimize()),
    h('button', { type: 'button', class: 'sb-winbtn sb-winclose', title: t('ui.action.close'), 'aria-label': t('ui.action.close'), onclick: () => wv.postMessage('close') }, icons.close()));
}

// File dialog of Windows (WAV or all files). Resolves with the path, or '' when cancelled.
export function pickFile() {
  const wv = host();
  if (!wv) return nativePick('file');
  return new Promise((resolve) => {
    const onMessage = (e) => {
      if (typeof e.data !== 'string' || !e.data.startsWith('file:')) return;
      wv.removeEventListener('message', onMessage);
      resolve(e.data.slice(5));
    };
    wv.addEventListener('message', onMessage);
    wv.postMessage('pick-file');
  });
}

// Folder dialog of Windows (the window asks the shell for it). Resolves with the path, or '' when cancelled.
export function pickFolder() {
  const wv = host();
  if (!wv) return nativePick('folder');
  return new Promise((resolve) => {
    const onMessage = (e) => {
      if (typeof e.data !== 'string' || !e.data.startsWith('folder:')) return;
      wv.removeEventListener('message', onMessage);
      resolve(e.data.slice(7));
    };
    wv.addEventListener('message', onMessage);
    wv.postMessage('pick-folder');
  });
}
