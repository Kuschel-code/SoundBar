// Voicemeeter Import app: reads a Voicemeeter settings file (XML) and applies what SoundBar knows.
// The XML is walked generically: elements that name a strip or bus ("Strip", "Bus", "IN", "OUT" with an index in the
// tag, a name or an attribute) turn their attributes into Voicemeeter-style assignments ("Strip(0).Gain = -3"),
// which the engine's script parser maps onto its parameters. Everything it does not know is listed.

import { h } from './dom.js';
import { t } from './i18n.js';

const KIND = { strip: 'Strip', in: 'Strip', input: 'Strip', bus: 'Bus', out: 'Bus', output: 'Bus' };
const MAX_FILE_BYTES = 2 * 1024 * 1024;
const SKIP = new Set(['name', 'label', 'index', 'id', 'type', 'version', 'xmlns']);

function contextOf(el) {
  const attributes = new Map(Array.from(el.attributes, (attr) => [attr.name.toLowerCase(), attr.value]));
  const sources = [el.localName, attributes.get('name') || '', attributes.get('label') || ''];
  for (const text of sources) {
    const m = /^(strip|in|input|bus|out|output)\W*(\d+)/i.exec(text) || /^(strip|in|input|bus|out|output)$/i.exec(text);
    if (!m) continue;
    const kind = KIND[m[1].toLowerCase()];
    const idx = m[2] !== undefined ? Number(m[2]) : Number(attributes.get('index') ?? attributes.get('id') ?? NaN);
    if (Number.isSafeInteger(idx) && idx >= 0 && idx < 256) return { kind, idx };
  }
  return null;
}

export function scriptFromXml(text) {
  if (/<!DOCTYPE|<!ENTITY/i.test(text)) return { lines: [], error: 'invalid_file' };
  const doc = new DOMParser().parseFromString(text, 'application/xml');
  if (doc.querySelector('parsererror')) return { lines: [], error: 'invalid_file' };
  const lines = [];
  for (const el of doc.getElementsByTagName('*')) {
    const ctx = contextOf(el);
    if (!ctx) continue;
    for (const a of el.attributes) {
      if (SKIP.has(a.name.toLowerCase()) || a.name.startsWith('xmlns:')) continue;
      let v = a.value.trim();
      if (v === '') continue;
      if (/^(true|on)$/i.test(v)) v = '1';
      else if (/^(false|off)$/i.test(v)) v = '0';
      lines.push(`${ctx.kind}(${ctx.idx}).${a.name} = ${/^-?[\d.]+$/.test(v) ? v : JSON.stringify(v)}`);
    }
  }
  return { lines };
}

export function vmImportGroup(scope, ctx, group) {
  const { conn } = ctx;
  const out = h('pre', { class: 'sb-changelog' });
  const info = h('p', { class: 'sb-mono', role: 'status' });
  const input = h('input', { type: 'file', accept: '.xml,text/xml', 'aria-label': t('app.sb.vm-import') });
  const ui = (key) => t('ui.vm_import.' + key);
  const apply = h('button', { type: 'button', class: 'sb-btn sb-primary', disabled: true }, t('ui.action.apply'));
  let preview = [], generation = 0, closed = false, applying = false;
  scope.add(() => { closed = true; });
  input.addEventListener('change', async () => {
    const current = ++generation;
    preview = [];
    apply.disabled = true;
    out.textContent = info.textContent = '';
    const file = input.files?.[0];
    if (!file) return;
    if (file.size > MAX_FILE_BYTES) { info.textContent = ui('file_limit'); return; }
    try {
      const { lines, error } = scriptFromXml(await file.text());
      if (closed || current !== generation) return;
      if (error || !lines.length) { info.textContent = ui(error || 'empty'); return; }
      preview = lines;
      info.textContent = ui('review');
      out.textContent = preview.join('\n');
      apply.disabled = false;
    } catch {
      if (!closed && current === generation) info.textContent = ui('invalid_file');
    }
  });
  apply.addEventListener('click', async () => {
    if (!preview.length || applying) return;
    applying = true;
    apply.disabled = input.disabled = true;
    let applied = 0;
    const unmapped = [];
    for (let i = 0; i < preview.length && !closed; i += 40) {
      const part = preview.slice(i, i + 40);
      const reply = await conn.request('script', { text: part.join('\n') });
      applied += reply.applied || 0;
      if (reply.errors?.length) {
        for (const error of reply.errors) unmapped.push(typeof error === 'string' ? error : JSON.stringify(error));
      } else if (!reply.ok) unmapped.push(...part);
    }
    preview = [];
    applying = false;
    if (closed) return;
    input.disabled = false;
    input.value = '';
    info.textContent = `${ui('applied')} ${applied} · ${ui('unmapped')} ${unmapped.length}`;
    out.textContent = unmapped.join('\n');
  });
  return group(t('app.sb.vm-import'), input, apply, info, out);
}
