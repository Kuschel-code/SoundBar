import test from 'node:test';
import assert from 'node:assert/strict';
import { waveformAndBpm } from '../../apps/sb.dj/ui/index.mjs';

test('DJ Decks extracts a waveform and detects a steady 120 BPM rhythm', () => {
  const sampleRate = 44100;
  const left = new Float32Array(sampleRate * 12);
  for (let beat = 0; beat < 24; beat++) {
    for (let s = 0; s < 1200; s++) {
      left[beat * sampleRate / 2 + s] = Math.sin(s * 0.04) * (1 - s / 1200);
    }
  }
  const { bpm, peaks } = waveformAndBpm(left);
  assert.ok(Math.abs(bpm - 120) < 0.5, 'detected ' + bpm + ' BPM');
  assert.equal(peaks.length, 192);
  assert.ok(peaks.some((x) => x > 0.5));
  assert.ok(peaks.some((x) => x === 0));
});

test('DJ Decks leaves BPM unset for silence or insufficient audio', () => {
  const short = Float32Array.of(0, 0.9, 0, -0.5);
  assert.equal(waveformAndBpm(short).bpm, 0);
  assert.equal(waveformAndBpm(new Float32Array(32000 * 10), undefined, 32000).bpm, 0);
});
