// Voicemeeter Import app: reads a Voicemeeter settings file (XML) and applies what SoundBar knows.
// The XML is walked generically: elements that name a strip or bus ("Strip", "Bus", "IN", "OUT" with an index in the
// tag, a name or an attribute) turn their attributes into Voicemeeter-style assignments ("Strip(0).Gain = -3"),
// which the engine's script parser maps onto its parameters. Everything it does not know is listed.

import { h } from './dom.js';
import { t } from './i18n.js';

const KIND = { strip: 'Strip', in: 'Strip', input: 'Strip', bus: 'Bus', out: 'Bus', output: 'Bus' };
const SKIP = new Set(['name', 'label', 'index', 'id', 'type', 'version', 'xmlns']);

function contextOf(el) {
  const sources = [el.localName, el.getAttribute('name') || '', el.getAttribute('label') || ''];
  for (const text of sources) {
    const m = /^(strip|in|input|bus|out|output)\W*(\d+)/i.exec(text) || /^(strip|in|input|bus|out|output)$/i.exec(text);
    if (!m) continue;
    const kind = KIND[m[1].toLowerCase()];
    const idx = m[2] !== undefined ? Number(m[2]) : Number(el.getAttribute('index') ?? el.getAttribute('id') ?? NaN);
    if (Number.isFinite(idx)) return { kind, idx };
  }
  return null;
}

export function scriptFromXml(text) {
  const doc = new DOMParser().parseFromString(text, 'application/xml');
  if (doc.querySelector('parsererror')) return { lines: [], error: 'not valid XML' };
  const lines = [];
  for (const el of doc.getElementsByTagName('*')) {
    const ctx = contextOf(el);
    if (!ctx) continue;
    for (const a of el.attributes) {
      if (SKIP.has(a.name.toLowerCase())) continue;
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
  input.addEventListener('change', async () => {
    const file = input.files?.[0];
    if (!file) return;
    const { lines, error } = scriptFromXml(await file.text());
    if (error) { info.textContent = error; out.textContent = ''; return; }
    let applied = 0;
    const unmapped = [];
    for (let i = 0; i < lines.length; i += 40) {  // in batches so one bad name does not hide the rest
      const part = lines.slice(i, i + 40);
      const r = await conn.request('script', { text: part.join('\n') });
      applied += r.applied || 0;
      for (const e of r.errors || []) unmapped.push(typeof e === 'string' ? e : JSON.stringify(e));
    }
    info.textContent = `✓ ${applied}   ✗ ${unmapped.length}`;
    out.textContent = unmapped.join('\n');
  });
  return group(t('app.sb.vm-import'), input, info, out);
}
