const CHUNK_FRAMES = 32768;

function encodePcm(left, right, offset, frames) {
  const block = new DataView(new ArrayBuffer(frames * 4));
  for (let frame = 0; frame < frames; frame++) {
    for (let channel = 0; channel < 2; channel++) {
      const value = Math.max(-1, Math.min(1, (channel ? right : left)[offset + frame]));
      block.setInt16(frame * 4 + channel * 2, Math.round(value * (value < 0 ? 32768 : 32767)), true);
    }
  }
  const bytes = new Uint8Array(block.buffer);
  let raw = '';
  for (let offset = 0; offset < bytes.length; offset += 8192) {
    raw += String.fromCharCode(...bytes.subarray(offset, offset + 8192));
  }
  return btoa(raw);
}

export async function importPad(file, pad, request, cancelled) {
  if (!file?.size || file.size > 64 * 1024 * 1024) return false;
  let ticket;
  try {
    const decoder = new OfflineAudioContext(2, 1, 44100);
    const decoded = await decoder.decodeAudioData(await file.arrayBuffer());
    if (cancelled() || decoded.duration > 180) return false;
    const left = decoded.getChannelData(0);
    const right = decoded.numberOfChannels > 1 ? decoded.getChannelData(1) : left;
    const start = await request({ action: 'begin', pad, frames: left.length,
      sample_rate: decoded.sampleRate, title: Array.from(file.name).slice(0, 120).join('') });
    if (!start.ok) return false;
    ticket = start.ticket;
    for (let offset = 0; offset < left.length && !cancelled(); offset += CHUNK_FRAMES) {
      const frames = Math.min(CHUNK_FRAMES, left.length - offset);
      const reply = await request({ action: 'chunk', ticket, offset, pcm: encodePcm(left, right, offset, frames) });
      if (!reply.ok) return false;
    }
    if (cancelled()) return false;
    const end = await request({ action: 'commit', ticket });
    if (end.ok) ticket = undefined;
    return end.ok;
  } catch {
    return false;
  } finally {
    if (ticket) await request({ action: 'cancel', ticket });
  }
}
