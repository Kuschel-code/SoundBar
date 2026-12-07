// Analyzer page (Analyzer app): spectrum of a bus with peak hold, and a scrolling spectrogram below it.

import { h } from './dom.js';
import { t } from './i18n.js';
import { layoutInfo, busName } from './console.js';

const BANDS = 120;
const SIZES = [1024, 2048, 4096, 8192, 16384];
const LOW = -90, HIGH = 0;

// dB → colour for the spectrogram (dark → accent → white)
function heat(db) {
  const v = Math.max(0, Math.min(1, (db - LOW) / (HIGH - LOW)));
  const r = Math.round(255 * Math.min(1, v * 2)), g = Math.round(200 * Math.max(0, v * 1.6 - 0.3)), b = Math.round(60 + 160 * (1 - v) * v * 3);
  return `rgb(${r},${g},${Math.min(255, b)})`;
}

export function renderAnalyzer(scope, ctx) {
  const { conn, store } = ctx;
  const { buses } = layoutInfo(store, ctx.counts);
  let bus = 0;
  let size = 4096;
  let busy = false;
  const peaks = new Array(BANDS).fill(LOW);
  const supported = buses.filter((b) => b.index < (ctx.status.analyzer_buses ?? 16));
  const select = h('select', { class: 'sb-sel', 'aria-label': t('app.sb.analyzer') }, supported.map((b) => h('option', { value: String(b.index) }, busName(store, b))));
  const sizeSel = h('select', { class: 'sb-sel', 'aria-label': 'FFT' }, SIZES.map((s) => h('option', { value: String(s) }, `FFT ${s}`)));
  sizeSel.value = String(size);
  select.addEventListener('change', () => { bus = Number(select.value); peaks.fill(LOW); });
  sizeSel.addEventListener('change', () => { size = Number(sizeSel.value); });

  const W = 900, H1 = 260, H2 = 160;
  const spec = h('canvas', { class: 'sb-spec', width: W, height: H1, role: 'img', 'aria-label': t('app.sb.analyzer') });
  const gram = h('canvas', { class: 'sb-spec', width: W, height: H2, 'aria-hidden': 'true' });
  const sctx = spec.getContext('2d'), gctx = gram.getContext('2d');
  const css = (v) => getComputedStyle(document.documentElement).getPropertyValue(v).trim() || '#888';

  const drawGrid = () => {
    sctx.fillStyle = css('--panel');
    sctx.fillRect(0, 0, W, H1);
    sctx.strokeStyle = css('--line');
    sctx.fillStyle = css('--text3');
    sctx.font = '10px sans-serif';
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const x = (Math.log10(f / 20) / 3) * W;
      sctx.beginPath(); sctx.moveTo(x, 0); sctx.lineTo(x, H1); sctx.stroke();
      sctx.fillText(f >= 1000 ? `${f / 1000}k` : String(f), x + 3, H1 - 4);
    }
    for (const db of [-10, -20, -30, -40, -60, -80]) {
      const y = ((HIGH - db) / (HIGH - LOW)) * H1;
      sctx.beginPath(); sctx.moveTo(0, y); sctx.lineTo(W, y); sctx.stroke();
      sctx.fillText(String(db), 3, y - 2);
    }
  };

  const draw = (bands) => {
    drawGrid();
    const bw = W / bands.length;
    sctx.fillStyle = css('--accent');
    bands.forEach((db, i) => {
      peaks[i] = Math.max(db, peaks[i] - 0.6);
      const y = ((HIGH - Math.max(LOW, db)) / (HIGH - LOW)) * H1;
      sctx.fillRect(i * bw, y, Math.max(1, bw - 1), H1 - y);
    });
    sctx.fillStyle = css('--text');
    peaks.forEach((db, i) => { const y = ((HIGH - Math.max(LOW, db)) / (HIGH - LOW)) * H1; sctx.fillRect(i * bw, y, Math.max(1, bw - 1), 2); });
    // spectrogram: shift down one pixel row, draw the newest spectrum at the top
    gctx.drawImage(gram, 0, 0, W, H2 - 2, 0, 2, W, H2 - 2);
    bands.forEach((db, i) => { gctx.fillStyle = heat(db); gctx.fillRect(i * bw, 0, Math.max(1, bw), 2); });
  };

  const tick = async () => {
    if (busy || document.hidden || conn.state !== 'open') return;
    busy = true;
    try {
      const r = await conn.request('spectrum', { bus, size, bands: BANDS });
      if (r.ok) draw(r.bands);
    } finally { busy = false; }
  };
  const timer = setInterval(tick, 80);
  scope.add(() => clearInterval(timer));
  drawGrid();
  gctx.fillStyle = css('--bg');
  gctx.fillRect(0, 0, W, H2);
  return h('div', { class: 'sb-eqpage sb-scroll' }, h('div', { class: 'sb-eq-top' }, select, sizeSel), h('div', { class: 'sb-eq-wrap' }, spec), h('div', { class: 'sb-eq-wrap' }, gram));
}
