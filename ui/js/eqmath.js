// Frequency response of the EQ cells (RBJ "Audio EQ Cookbook" biquads), for the curve on the Equalizer page.

export const EQ_TYPES = ['peak', 'lshelf', 'hshelf', 'lp', 'hp', 'notch', 'bp'];

function coefficients(type, f0, gainDb, q, fs) {
  const w0 = 2 * Math.PI * Math.min(f0, fs * 0.49) / fs;
  const cos = Math.cos(w0);
  const A = 10 ** (gainDb / 40);
  const alpha = Math.sin(w0) / (2 * Math.max(q, 0.05));
  const sA = 2 * Math.sqrt(A) * alpha;
  switch (type) {
    case 'lshelf': return [A * ((A + 1) - (A - 1) * cos + sA), 2 * A * ((A - 1) - (A + 1) * cos), A * ((A + 1) - (A - 1) * cos - sA),
      (A + 1) + (A - 1) * cos + sA, -2 * ((A - 1) + (A + 1) * cos), (A + 1) + (A - 1) * cos - sA];
    case 'hshelf': return [A * ((A + 1) + (A - 1) * cos + sA), -2 * A * ((A - 1) + (A + 1) * cos), A * ((A + 1) + (A - 1) * cos - sA),
      (A + 1) - (A - 1) * cos + sA, 2 * ((A - 1) - (A + 1) * cos), (A + 1) - (A - 1) * cos - sA];
    case 'lp': return [(1 - cos) / 2, 1 - cos, (1 - cos) / 2, 1 + alpha, -2 * cos, 1 - alpha];
    case 'hp': return [(1 + cos) / 2, -(1 + cos), (1 + cos) / 2, 1 + alpha, -2 * cos, 1 - alpha];
    case 'notch': return [1, -2 * cos, 1, 1 + alpha, -2 * cos, 1 - alpha];
    case 'bp': return [alpha, 0, -alpha, 1 + alpha, -2 * cos, 1 - alpha];
    default: return [1 + alpha * A, -2 * cos, 1 - alpha * A, 1 + alpha / A, -2 * cos, 1 - alpha / A];  // peak
  }
}

// Level of one cell at frequency f in dB. Low-/high-pass slopes of 24, 36, 48 dB/oct are cascaded 12 dB stages.
export function cellResponseDb(cell, f, fs = 48000) {
  if (cell.on === false) return 0;
  const [b0, b1, b2, a0, a1, a2] = coefficients(cell.type || 'peak', cell.freq, cell.gain || 0, cell.q || 1, fs);
  const w = 2 * Math.PI * f / fs;
  const c1 = Math.cos(w), s1 = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w);
  const num = (b0 + b1 * c1 + b2 * c2) ** 2 + (b1 * s1 + b2 * s2) ** 2;
  const den = (a0 + a1 * c1 + a2 * c2) ** 2 + (a1 * s1 + a2 * s2) ** 2;
  let db = 10 * Math.log10(Math.max(num, 1e-30) / Math.max(den, 1e-30));
  if ((cell.type === 'lp' || cell.type === 'hp') && cell.slope) db *= Math.max(1, Number(cell.slope) / 12);
  return db;
}

export function totalResponseDb(cells, f, fs = 48000) {
  let db = 0;
  for (const c of cells) db += cellResponseDb(c, f, fs);
  return db;
}

export const LOG_MIN = Math.log10(20);
export const LOG_MAX = Math.log10(20000);
export const freqToX = (f, w) => ((Math.log10(Math.max(20, Math.min(20000, f))) - LOG_MIN) / (LOG_MAX - LOG_MIN)) * w;
export const xToFreq = (x, w) => 10 ** (LOG_MIN + (Math.max(0, Math.min(w, x)) / w) * (LOG_MAX - LOG_MIN));
export const gainToY = (g, h, range) => ((range - Math.max(-range, Math.min(range, g))) / (2 * range)) * h;
export const yToGain = (y, h, range) => range - (Math.max(0, Math.min(h, y)) / h) * 2 * range;

// Typed value of a dial ("2,5", "-3 dB", "1.5k", "2 kHz") → number, or null when it is not one.
export function parseTyped(text) {
  const m = /^\s*([+-]?\d*[.,]?\d+)\s*(k)?\s*(?:hz|db)?\s*$/i.exec(String(text));
  if (!m) return null;
  const n = Number(m[1].replace(',', '.')) * (m[2] ? 1000 : 1);
  return Number.isFinite(n) ? n : null;
}
