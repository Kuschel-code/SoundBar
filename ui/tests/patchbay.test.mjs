import test from 'node:test';
import assert from 'node:assert/strict';
import { cablePath, cablePoint, levelPos, routeKey } from '../js/patchbay.js';

test('route key matches the engine path', () => {
  assert.equal(routeKey(2, 1), 'strip[2].route[1]');
});

test('cable leaves and arrives horizontally', () => {
  const d = cablePath(0, 10, 200, 90);
  assert.match(d, /^M0\.0 10\.0C/);
  assert.ok(d.endsWith('200.0 90.0'));
});

test('cable point runs from start to end and stays between', () => {
  assert.deepEqual(cablePoint(0, 0, 100, 50, 0), { x: 0, y: 0 });
  const end = cablePoint(0, 0, 100, 50, 1);
  assert.ok(Math.abs(end.x - 100) < 1e-9 && Math.abs(end.y - 50) < 1e-9);
  const mid = cablePoint(0, 0, 100, 50, 0.5);
  assert.ok(mid.x > 0 && mid.x < 100 && mid.y > 0 && mid.y < 50);
});

test('level position is clamped like the meters', () => {
  assert.equal(levelPos(-144), 0);
  assert.equal(levelPos(20), 1);
  assert.ok(Math.abs(levelPos(-27) - 0.5) < 1e-9);
});
