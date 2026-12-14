import test from 'node:test';
import assert from 'node:assert/strict';
import { matrixPage, activeSends } from '../js/matrix.js';

test('matrix keeps stored strip IDs and excludes removed tracks', () => {
  const page = matrixPage([
    { index: 4, name: 'Entrée podcast' },
    { index: 0, name: 'Entrée test', removed: true },
    { index: 8, name: 'Music' },
  ], 'entree pod', 0, 8);
  assert.deepEqual(page.items.map(({ index }) => index), [4]);
  assert.equal(page.total, 1);
});

test('matrix pages large layouts and adjusts an offset after removal', () => {
  const buses = Array.from({ length: 19 }, (_, index) => ({ index, name: 'Output ' + index }));
  const second = matrixPage(buses, '', 8, 8);
  assert.equal(second.offset, 8);
  assert.deepEqual(second.items.map(({ index }) => index), [8, 9, 10, 11, 12, 13, 14, 15]);
  const filtered = matrixPage(buses, '18', 8, 8);
  assert.equal(filtered.offset, 0);
  assert.deepEqual(filtered.items.map(({ index }) => index), [18]);
});

test('active sends count the routed outputs and skip removed ones', () => {
  const buses = [{ index: 0 }, { index: 1 }, { index: 2, removed: true }, { index: 3 }];
  assert.equal(activeSends(buses, (bus) => bus.index !== 3), 2);
  assert.equal(activeSends(buses, () => true), 3);
  assert.equal(activeSends([], () => true), 0);
});
