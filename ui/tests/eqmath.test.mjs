import test from 'node:test';
import assert from 'node:assert/strict';
import { parseTyped, cellResponseDb, totalResponseDb, freqToX, xToFreq, gainToY, yToGain } from '../js/eqmath.js';

const near = (a, b, tol = 0.05) => assert.ok(Math.abs(a - b) <= tol, `${a} is not near ${b}`);

test('a peak cell reaches its gain at its frequency and is flat far away', () => {
  const c = { on: true, type: 'peak', freq: 1000, gain: 6, q: 1.41 };
  near(cellResponseDb(c, 1000), 6);
  near(cellResponseDb(c, 20), 0, 0.2);
  near(cellResponseDb(c, 20000), 0, 0.5);
});

test('shelves reach their gain on their side only', () => {
  const lo = { type: 'lshelf', freq: 200, gain: 9, q: 1 };
  near(cellResponseDb(lo, 20), 9, 0.5);
  near(cellResponseDb(lo, 10000), 0, 0.3);
  const hi = { type: 'hshelf', freq: 5000, gain: -6, q: 1 };
  near(cellResponseDb(hi, 20000), -6, 0.8);
  near(cellResponseDb(hi, 100), 0, 0.3);
});

test('filters: low-pass cuts the top, high-pass the bottom, notch the middle; off cells do nothing', () => {
  assert.ok(cellResponseDb({ type: 'lp', freq: 1000, q: 0.7 }, 10000) < -20);
  assert.ok(cellResponseDb({ type: 'hp', freq: 1000, q: 0.7 }, 100) < -20);
  assert.ok(cellResponseDb({ type: 'notch', freq: 1000, q: 5 }, 1000) < -30);
  assert.equal(cellResponseDb({ on: false, type: 'peak', freq: 1000, gain: 12, q: 1 }, 1000), 0);
});

test('steeper slopes cut more; the sum adds up', () => {
  const a = cellResponseDb({ type: 'lp', freq: 1000, q: 0.7, slope: '12' }, 4000);
  const b = cellResponseDb({ type: 'lp', freq: 1000, q: 0.7, slope: '24' }, 4000);
  assert.ok(b < a * 1.9 && b > a * 2.1 || Math.abs(b - 2 * a) < 0.01);
  const cells = [{ type: 'peak', freq: 1000, gain: 3, q: 1 }, { type: 'peak', freq: 1000, gain: 3, q: 1 }];
  near(totalResponseDb(cells, 1000), 6);
});

test('axis mapping round-trips', () => {
  near(xToFreq(freqToX(1000, 800), 800), 1000, 0.5);
  near(yToGain(gainToY(6, 300, 18), 300, 18), 6, 0.01);
  assert.equal(Math.round(freqToX(20, 800)), 0);
  assert.equal(Math.round(freqToX(20000, 800)), 800);
});

test('typed dial values accept comma, units and k', () => {
  assert.equal(parseTyped('2,5'), 2.5);
  assert.equal(parseTyped('-3 dB'), -3);
  assert.equal(parseTyped('1.5k'), 1500);
  assert.equal(parseTyped('2 kHz'), 2000);
  assert.equal(parseTyped('440 Hz'), 440);
  assert.equal(parseTyped('abc'), null);
  assert.equal(parseTyped(''), null);
});
