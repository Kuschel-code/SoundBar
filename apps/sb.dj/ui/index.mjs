const RATE = 44100;
const WINDOW = 441;
const PEAKS = 192;
const MAX_SECONDS = 720;
const FRAMES_PER_CHUNK = 65536;
const RADIAL_SPEED = 200;

export function waveformAndBpm(left, right = left, rate = RATE) {
  const count = left.length;
  const peaks = Array(PEAKS).fill(0);
  const windowSize = Math.round(rate * WINDOW / RATE);
  const envelope = new Float32Array(Math.min(Math.floor(count / windowSize), 9000));
  let sum = 0, bass = 0;
  for (let i = 0; i < count; i++) {
    const mono = (left[i] + right[i]) * 0.5;
    const bin = Math.min(PEAKS - 1, Math.floor(i * PEAKS / count));
    peaks[bin] = Math.max(peaks[bin], Math.abs(left[i]), Math.abs(right[i]));
    if (i < envelope.length * windowSize) {
      bass += (mono - bass) * 0.045;
      sum += bass * bass;
      if ((i + 1) % windowSize === 0) {
        envelope[Math.floor(i / windowSize)] = Math.sqrt(sum / windowSize);
        sum = 0;
      }
    }
  }
  const flux = envelope.map((level, i) => i ? Math.max(0, level - envelope[i - 1] * 1.08) : 0);
  const windowRate = rate / windowSize;
  const first = Math.floor(windowRate * 60 / 180);
  const last = Math.ceil(windowRate * 60 / 68);
  const scores = new Float32Array(last + 2);
  const average = flux.reduce((total, x) => total + x, 0) / Math.max(1, flux.length);
  for (let lag = first; lag <= last; lag++) {
    let a2 = 0, b2 = 0, cross = 0;
    for (let i = lag; i < flux.length; i++) {
      const a = flux[i] - average, b = flux[i - lag] - average;
      cross += a * b;
      a2 += a * a;
      b2 += b * b;
    }
    const bpm = 60 * windowRate / lag;
    scores[lag] = cross / (Math.sqrt(a2 * b2) || 1) * (bpm >= 88 && bpm <= 155 ? 1 : 0.88);
  }
  let best = first;
  for (let lag = first + 1; lag <= last; lag++) if (scores[lag] > scores[best]) best = lag;
  let bpm = 0;
  if (envelope.length >= windowRate * 5 && average > 0.00005 && scores[best] >= 0.18) {
    const a = scores[best - 1], b = scores[best], c = scores[best + 1];
    const correction = best > first && best < last && a + c !== 2 * b
      ? Math.max(-0.5, Math.min(0.5, 0.5 * (a - c) / (a + c - 2 * b))) : 0;
    bpm = Math.round(600 * windowRate / (best + correction)) / 10;
  }
  return { peaks: peaks.map((value) => Math.min(1, Math.round(value * 1000) / 1000)), bpm };
}

function pcmChunk(left, right, begin, count) {
  const out = new DataView(new ArrayBuffer(count * 4));
  for (let i = 0; i < count; i++) {
    const l = Math.max(-1, Math.min(1, left[begin + i]));
    const r = Math.max(-1, Math.min(1, right[begin + i]));
    out.setInt16(i * 4, Math.round(l * (l < 0 ? 32768 : 32767)), true);
    out.setInt16(i * 4 + 2, Math.round(r * (r < 0 ? 32768 : 32767)), true);
  }
  const bytes = new Uint8Array(out.buffer);
  let raw = '';
  for (let i = 0; i < bytes.length; i += 8192) raw += String.fromCharCode(...bytes.subarray(i, i + 8192));
  return btoa(raw);
}

const clock = (seconds = 0) => {
  const s = Math.max(0, Math.floor(seconds));
  return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
};

const EMPTY = { title: '', seconds: 0, duration: 0, speed: 1, bpm: 0, cue: 0, volume: 1, playing: false };

export function mount(view, { h, t, outputs, request }) {
  view.classList.add('sb-dj');
  view.dir = 'ltr';  // A/B and the left-to-right crossfader match a physical controller.
  const text = (key) => t('ui.dj.' + key);
  const media = window.matchMedia('(prefers-reduced-motion: reduce)');
  const messages = new Set(['app_required', 'file_limit', 'file_error', 'deck_empty', 'recording_active',
    'output_unavailable', 'track_limit', 'upload_expired']);
  const message = h('div', { class: 'dj-message', role: 'status' });
  const button = (label, fn, props = {}) => h('button', { type: 'button', class: 'sb-btn', onclick: fn, ...props }, label);
  const state = [
    { ...EMPTY, waveform: [], seen: performance.now(), sending: null },
    { ...EMPTY, waveform: [], seen: performance.now(), sending: null },
  ];
  let routeBusy = false;
  let disposed = false, frame = 0, pollTimer, sequence = 0, accepted = 0, crossfader = 0;
  const update = (reply, serial) => {
    if (disposed || !reply.ok || !reply.decks || serial < accepted) return;
    accepted = serial;
    for (const [i, values] of reply.decks.entries()) Object.assign(state[i], values, { seen: performance.now() });
    if ('bus' in reply && !routeBusy)
      destination.value = reply.strip < 0 && reply.bus < 0 ? String(outputs[0]?.index ?? '') : String(reply.bus);
    if ('crossfader' in reply) {
      crossfader = reply.crossfader;
      if (document.activeElement !== blend) blend.value = String(crossfader);
    }
    decks.forEach(drawDeck);
  };
  const error = (code) => {
    if (!disposed) message.textContent = text(messages.has(code) ? code : 'file_error');
  };
  const send = async (action, data = {}, report = true) => {
    const serial = ++sequence;
    const reply = await request({ action, ...data });
    if (report && !reply.ok) error(reply.error);
    update(reply, serial);
    return reply;
  };
  const status = async (waveform = false) => {
    const reply = await send('status', { waveform }, false);
    if (!disposed) {
      if (!reply.ok) error(reply.error);
      pollTimer = setTimeout(status, 180);
    }
  };

  const allocate = async (i, file) => {
    const deck = state[i];
    if (deck.sending || disposed) return;
    if (!file || file.size === 0 || file.size > 160 * 1024 * 1024) { error('file_limit'); return; }
    const upload = { ticket: 0 };
    deck.sending = upload;
    message.textContent = text('loading');
    drawDeck(decks[i]);
    try {
      const decoder = new OfflineAudioContext(2, 1, RATE);
      const decoded = await decoder.decodeAudioData(await file.arrayBuffer());
      if (disposed) return;
      if (decoded.duration > MAX_SECONDS) { error('file_limit'); return; }
      const left = decoded.getChannelData(0), right = decoded.numberOfChannels > 1 ? decoded.getChannelData(1) : left;
      const { peaks, bpm } = waveformAndBpm(left, right, decoded.sampleRate);
      const start = await send('begin', { deck: i, frames: left.length, sample_rate: decoded.sampleRate,
        title: Array.from(file.name).slice(0, 120).join(''), bpm, waveform: peaks, bus: Number(destination.value) });
      if (!start.ok) return;
      upload.ticket = start.ticket;
      for (let offset = 0; offset < left.length && !disposed; offset += FRAMES_PER_CHUNK) {
        const length = Math.min(FRAMES_PER_CHUNK, left.length - offset);
        const sent = await send('chunk', { deck: i, ticket: upload.ticket, offset: offset * 2,
          pcm: pcmChunk(left, right, offset, length) });
        if (!sent.ok) return;
        progress(decks[i], (offset + length) / left.length);
      }
      if (!disposed) {
        const ended = await send('commit', { deck: i, ticket: upload.ticket });
        if (ended.ok) {
          upload.ticket = 0;
          message.textContent = '';
        }
      }
    } catch { error('file_error'); }
    finally {
      if (upload.ticket) await send('cancel', { deck: i, ticket: upload.ticket }, false);
      deck.sending = null;
      if (!disposed) {
        decks[i].loader.classList.remove('loading');
        drawDeck(decks[i]);
      }
    }
  };

  const output = (label, control) => h('label', { class: 'dj-field' }, h('span', null, label), control);
  const destination = h('select', { class: 'sb-sel', 'aria-label': text('output') },
    outputs.map((bus) => h('option', { value: String(bus.index) }, bus.label)));
  destination.addEventListener('change', async () => {
    routeBusy = true;
    try {
      const reply = await send('route', { bus: Number(destination.value) });
      if (reply.ok) {
        destination.value = String(reply.bus);
        message.textContent = '';
      }
    } finally { routeBusy = false; }
  });
  const blend = h('input', { type: 'range', min: -1, max: 1, step: 0.01, value: '0',
    class: 'dj-crossfader', 'aria-label': text('crossfader') });
  const crossReadout = h('output', { class: 'sb-mono dj-balance-value' }, 'A · B');
  function liveControl(el, action, field, params) {
    let busy = false, newer = false;
    const apply = async () => {
      if (busy) { newer = true; return; }
      busy = true;
      do {
        newer = false;
        await send(action, { ...params, [field]: Number(el.value) }, !disposed);
      } while (newer && !disposed);
      busy = false;
    };
    el.addEventListener('input', apply);
  }
  liveControl(blend, 'crossfader', 'value', {});

  function progress(deck, value) {
    deck.loader.classList.add('loading');
    deck.loader.style.setProperty('--uploaded', (100 * value).toFixed(0) + '%');
  }

  function buildDeck(i) {
    const letter = i ? 'B' : 'A';
    const prefix = 'DJ ' + letter;
    const current = state[i];
    const title = h('h2', { class: 'dj-song', dir: 'auto' }, text('empty'));
    const bpmReadout = h('output', { class: 'dj-bpm sb-mono' }, '—');
    const bpmEdit = h('input', { class: 'sb-in sb-mono dj-bpm-edit', type: 'number', min: 40, max: 300, step: 0.1,
      placeholder: 'BPM', 'aria-label': prefix + ' · ' + text('original_bpm') });
    bpmEdit.addEventListener('change', () => send('bpm', { deck: i, value: bpmEdit.valueAsNumber || 0 }));
    const disc = h('div', { class: 'dj-disc', 'aria-hidden': 'true' },
      h('div', { class: 'dj-vinyl' }, h('i'), h('i'), h('i')), h('div', { class: 'dj-spindle' }), h('div', { class: 'dj-needle' }));
    const chooser = h('input', { type: 'file', accept: 'audio/*,.mp3,.wav,.flac,.ogg,.opus,.aac,.m4a,.aif,.aiff', hidden: true });
    chooser.addEventListener('change', () => { const [file] = chooser.files; chooser.value = ''; allocate(i, file); });
    const loader = button(text('load_track'), () => chooser.click(), { class: 'sb-btn dj-load' });
    const waveform = h('canvas', { width: 640, height: 66, class: 'dj-wave', 'aria-hidden': 'true' });
    const seek = h('input', { type: 'range', min: 0, max: 1, value: '0', step: 0.1, 'aria-label': prefix + ' · ' + t('ui.recorder.position') });
    let seeking = false;
    seek.addEventListener('input', () => { seeking = true; });
    seek.addEventListener('change', async () => {
      try { await send('seek', { deck: i, seconds: Number(seek.value) }); }
      finally { seeking = false; }
    });
    seek.addEventListener('blur', () => { seeking = false; });
    const timeline = h('output', { class: 'sb-mono' }, '0:00 / 0:00');
    const play = button(t('ui.recorder.play'), () => send(current.playing ? 'pause' : 'play', { deck: i }), { class: 'sb-btn dj-play' });
    const cue = button(text('cue'), () => send('cue', { deck: i }));
    const setCue = button(text('set_cue'), () => send('set_cue', { deck: i }));
    const eject = button(text('eject'), () => send('eject', { deck: i }));
    const match = button(text('match_tempo'), () => {
      const other = state[1 - i];
      send('speed', { deck: i, value: other.bpm * other.speed / current.bpm });
    });
    const rate = h('input', { type: 'range', min: 0.5, max: 1.5, step: 0.001, value: '1',
      'aria-label': prefix + ' · ' + text('tempo') });
    const rateText = h('output', { class: 'sb-mono dj-rate-value' }, '0.0%');
    const rateReset = button(t('ui.action.reset'), () => send('speed', { deck: i, value: 1 }), { class: 'sb-btn dj-reset' });
    liveControl(rate, 'speed', 'value', { deck: i });
    const volume = h('input', { type: 'range', min: 0, max: 1, step: 0.01, value: '1',
      'aria-label': prefix + ' · ' + t('ui.console.level') });
    liveControl(volume, 'volume', 'value', { deck: i });
    const el = h('section', { class: 'dj-deck deck-' + letter, 'aria-label': prefix },
      h('header', { class: 'dj-deck-top' },
        h('span', { class: 'dj-deck-letter' }, letter),
        h('div', { class: 'dj-deck-title' }, title),
        h('div', { class: 'dj-bpm-group' }, bpmReadout, h('span', { class: 'dj-unit' }, 'BPM'))),
      h('div', { class: 'dj-platter-zone' },
        h('div', { class: 'dj-platter' }, disc),
        h('div', { class: 'dj-pitch' }, output(text('tempo'), rate), rateText, rateReset, match)),
      h('div', { class: 'dj-file' }, chooser, loader, h('span', { class: 'dj-drop-copy sb-hint' }, text('drop_track'))),
      h('div', { class: 'dj-trackline' }, waveform, seek),
      h('div', { class: 'dj-timeline' }, timeline, bpmEdit),
      h('div', { class: 'dj-transport' }, play, cue, setCue, eject),
      output(t('ui.console.level'), volume));
    let inside = 0;
    el.addEventListener('dragenter', (event) => {
      if (!event.dataTransfer?.types.includes('Files')) return;
      event.preventDefault();
      inside++;
      el.classList.add('dropping');
    });
    el.addEventListener('dragover', (event) => {
      if (event.dataTransfer?.types.includes('Files')) { event.preventDefault(); event.dataTransfer.dropEffect = 'copy'; }
    });
    el.addEventListener('dragleave', () => { if (--inside <= 0) { inside = 0; el.classList.remove('dropping'); } });
    el.addEventListener('drop', (event) => {
      event.preventDefault();
      inside = 0;
      el.classList.remove('dropping');
      if (event.dataTransfer.files.length) allocate(i, event.dataTransfer.files[0]);
    });
    return { i, el, title, disc, waveform, seek, timeline, rate, rateText, rateReset, match, volume, bpmEdit,
      bpmReadout, play, cue, setCue, eject, loader, seeking: () => seeking, last: null };
  }
  const decks = [buildDeck(0), buildDeck(1)];

  function drawDeck(deck) {
    const current = state[deck.i];
    const other = state[1 - deck.i];
    const ready = current.duration > 0;
    const busy = !!current.sending;
    deck.title.textContent = current.title || text('empty');
    deck.title.title = current.title;
    deck.el.classList.toggle('playing', current.playing);
    deck.seek.max = String(current.duration || 1);
    const playback = current.playing ? t('ui.recorder.pause') : t('ui.recorder.play');
    deck.play.textContent = (current.playing ? 'Ⅱ ' : '▶ ') + playback;
    deck.play.setAttribute('aria-pressed', String(current.playing));
    for (const control of [deck.play, deck.seek, deck.cue, deck.setCue, deck.eject, deck.rate, deck.rateReset, deck.bpmEdit])
      control.disabled = !ready || busy;
    deck.loader.disabled = busy || outputs.length === 0;
    const ratio = other.bpm * other.speed / current.bpm;
    deck.match.disabled = !ready || !other.duration || !Number.isFinite(ratio) || ratio < 0.5 || ratio > 1.5 || busy;
    if (document.activeElement !== deck.rate) deck.rate.value = String(current.speed);
    if (document.activeElement !== deck.volume) deck.volume.value = String(current.volume);
    if (document.activeElement !== deck.bpmEdit) deck.bpmEdit.value = current.bpm ? String(current.bpm) : '';
    deck.bpmReadout.textContent = current.bpm ? (current.bpm * current.speed).toFixed(1) : '—';
    const percent = (current.speed - 1) * 100;
    deck.rateText.textContent = (percent > 0 ? '+' : '') + percent.toFixed(1) + '%';
    deck.cue.title = text('cue') + ' · ' + clock(current.cue);
  }

  function drawWave(deck, position) {
    const stateDeck = state[deck.i];
    const canvas = deck.waveform;
    const cursor = Math.round(canvas.width * position);
    if (deck.last?.cursor === cursor && deck.last.peaks === stateDeck.waveform && deck.last.cue === stateDeck.cue) return;
    deck.last = { cursor, peaks: stateDeck.waveform, cue: stateDeck.cue };
    const g = canvas.getContext('2d');
    const { width, height } = canvas;
    g.clearRect(0, 0, width, height);
    g.strokeStyle = '#ffffff22';
    g.beginPath();
    g.moveTo(0, height / 2);
    g.lineTo(width, height / 2);
    g.stroke();
    if (!stateDeck.waveform.length) return;
    const accent = deck.i ? '#e5ad68' : '#74d5cf';
    const dx = width / stateDeck.waveform.length;
    stateDeck.waveform.forEach((value, i) => {
      const bar = Math.max(2, value * (height - 7));
      const x = i * dx;
      g.fillStyle = x <= cursor ? accent : accent + '55';
      g.fillRect(x, (height - bar) / 2, Math.max(1, dx - 1), bar);
    });
    g.fillStyle = '#ece8e1';
    if (stateDeck.cue > 0) g.fillRect((stateDeck.cue / stateDeck.duration) * width, 0, 1, height);
    g.fillRect(Math.min(width - 1, cursor), 0, 2, height);
  }

  function paint(now) {
    for (const deck of decks) {
      const d = state[deck.i];
      const position = deck.seeking() ? Number(deck.seek.value) :
        Math.min(d.duration, d.seconds + (d.playing ? Math.min(0.3, (now - d.seen) / 1000) * d.speed : 0));
      if (!deck.seeking()) deck.seek.value = String(position);
      if (!media.matches) deck.disc.style.setProperty('--angle', (position * RADIAL_SPEED % 360) + 'deg');
      const display = clock(position) + ' / ' + clock(d.duration);
      if (deck.timeline.textContent !== display) deck.timeline.textContent = display;
      drawWave(deck, d.duration ? position / d.duration : 0);
    }
    crossReadout.textContent = Math.abs(crossfader) < 0.005 ? 'A · B' :
      (crossfader < 0 ? 'A ' : 'B ') + Math.round(Math.abs(crossfader) * 100) + '%';
    frame = requestAnimationFrame(paint);
  }

  view.replaceChildren(h('style', null, STYLE),
    h('header', { class: 'dj-header' }, h('h1', null, t('app.sb.dj')), output(text('output'), destination)),
    h('div', { class: 'dj-stage' }, decks[0].el,
      h('div', { class: 'dj-mixer' }, output(text('crossfader'), blend),
        h('div', { class: 'dj-balance' }, h('span', null, 'A'), crossReadout, h('span', null, 'B'))),
      decks[1].el),
    message);
  decks.forEach(drawDeck);
  status(true);
  frame = requestAnimationFrame(paint);
  return () => {
    disposed = true;
    cancelAnimationFrame(frame);
    clearTimeout(pollTimer);
  };
}

const STYLE = `
.sb-dj { flex: 1; min-height: 0; overflow: auto; padding: 18px clamp(12px, 2.5vw, 36px) 28px; color: var(--text); }
.dj-header { max-width: 1340px; display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 12px 24px; margin: 0 auto 13px; }
.dj-header h1 { margin: 0; font-size: 21px; font-weight: 650; letter-spacing: -.025em; }
.dj-header .dj-field { display: flex; align-items: center; gap: 8px; }
.dj-header .sb-sel { width: min(230px, 55vw); }
.dj-stage { max-width: 1340px; margin-inline: auto; display: grid; grid-template-columns: minmax(0, 1fr) clamp(118px, 15vw, 205px) minmax(0, 1fr); align-items: center; gap: 12px; }
.dj-deck { min-width: 0; --deck: #74d5cf; display: grid; gap: 10px; padding: 14px; border: 1px solid var(--line); border-radius: 6px; background: var(--panel); }
.dj-deck.deck-B { --deck: #e5ad68; }
.dj-deck.dropping { outline: 2px solid var(--deck); outline-offset: -2px; }
.dj-deck-top { min-width: 0; display: grid; grid-template-columns: auto minmax(0,1fr) auto; gap: 9px; align-items: center; padding-bottom: 10px; border-bottom: 1px solid var(--line); }
.dj-deck-letter { color: var(--on-accent); font-weight: 700; background: var(--deck); border-radius: 3px; min-width: 26px; padding: 5px 7px; text-align: center; }
.dj-song { font-size: 13px; font-weight: 650; margin: 0; overflow: hidden; white-space: nowrap; text-overflow: ellipsis; }
.dj-bpm-group { display: flex; align-items: baseline; gap: 5px; }
.dj-bpm { font-size: 20px; line-height: 1; }
.dj-unit,.dj-field span { color: var(--text2); font-size: 11px; }
.dj-platter-zone { display: grid; grid-template-columns: minmax(0, 1fr) minmax(74px, .34fr); gap: 12px; align-items: center; }
.dj-platter { justify-self: center; width: min(100%, 236px); aspect-ratio: 1; padding: 8px; }
.dj-disc { position: relative; width: 100%; height: 100%; border: 2px solid var(--line2); border-radius: 50%; background: var(--raised); display: grid; place-items: center; box-shadow: 0 0 0 4px var(--meter-bg); }
.dj-vinyl { position: absolute; inset: 5%; border-radius: 50%; background: repeating-radial-gradient(circle, var(--meter-bg) 0 3px, var(--hover) 4px 5px, var(--panel) 6px 9px); transform: rotate(var(--angle, 0deg)); }
.dj-vinyl::before { content: ''; position: absolute; inset: 29%; border-radius: 50%; background: var(--deck); opacity: .8; }
.dj-vinyl i:first-child { position: absolute; z-index: 1; top: 16%; left: calc(50% - 1px); width: 2px; height: 13%; background: var(--text); }
.dj-vinyl i:nth-child(2) { position: absolute; inset: 33%; border: 1px solid var(--bg); border-radius: 50%; }
.dj-vinyl i:nth-child(3) { position: absolute; inset: 39%; border: 1px solid var(--bg); border-radius: 50%; }
.dj-spindle { position: relative; width: 8%; aspect-ratio: 1; border-radius: 50%; background: var(--panel); border: 1px solid var(--text2); }
.dj-needle { position: absolute; top: -4px; left: calc(50% - 7px); width: 14px; height: 3px; border-radius: 2px; background: var(--text3); }
.playing .dj-needle { background: var(--deck); }
.dj-pitch { display: grid; gap: 8px; min-width: 0; }
.dj-pitch .sb-btn { justify-self: start; white-space: normal; text-align: start; font-size: 11px; }
.dj-field { display: grid; gap: 3px; min-width: 0; }
.dj-pitch input,.dj-field input,.dj-trackline input { width: 100%; margin: 0; accent-color: var(--deck, var(--accent)); }
.dj-rate-value { color: var(--text2); font-size: 11px; }
.dj-file,.dj-transport,.dj-timeline { display: flex; align-items: center; gap: 6px 10px; flex-wrap: wrap; }
.dj-file .dj-load.loading { background-image: linear-gradient(90deg, var(--accent-tint) var(--uploaded, 0%), transparent 0); }
.dj-wave { width: 100%; height: 52px; display: block; border: 1px solid var(--line); background: var(--meter-bg); border-radius: 4px; }
.dj-trackline { position: relative; }
.dj-trackline input { position: absolute; inset: 0; height: 100%; opacity: 0; cursor: ew-resize; }
.dj-trackline:focus-within { outline: 2px solid var(--deck); }
.dj-bpm-edit { width: 84px; margin-inline-start: auto; }
.dj-timeline { color: var(--text2); }
.dj-transport { padding: 8px 0; border-top: 1px solid var(--line); }
.dj-transport .sb-btn { min-height: 32px; }
.dj-play[aria-pressed="true"] { background: var(--deck); color: var(--on-accent); border-color: var(--deck); }
.dj-mixer { align-self: stretch; display: flex; flex-direction: column; justify-content: flex-end; gap: 9px; padding: 12px; border: 1px solid var(--line); border-radius: 6px; }
.dj-mixer .dj-field { margin-bottom: 1px; }
.dj-balance { display: flex; align-items: center; justify-content: space-between; font-size: 11px; }
.dj-balance > span:first-child { color: #74d5cf; }
.dj-balance > span:last-child { color: #e5ad68; }
.dj-message { max-width: 1340px; margin: 10px auto 0; color: var(--text2); }
.dj-message:empty { display: none; }
@media (max-width: 900px) { .dj-stage { grid-template-columns: repeat(2, minmax(0,1fr)); align-items: start; }
  .dj-mixer { grid-column: 1 / -1; grid-row: 2; } }
@media (max-width: 530px) { .dj-stage { grid-template-columns: minmax(0,1fr); }
  .dj-mixer { grid-row: 3; } .dj-header .sb-sel { width: auto; max-width: 70vw; } }
`;
