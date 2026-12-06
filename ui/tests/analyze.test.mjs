import test from 'node:test';
import assert from 'node:assert/strict';
import { suggest, describeDevice } from '../js/analyze.js';

const dev = (o) => ({ api: 'wasapi', virtual: false, default: false, kind: 'other', bus: 'other', ...o });

test('A1 is the Windows default unless that is a virtual device', () => {
  const list = [
    dev({ id: 'v', name: 'Voicemeeter VAIO3 Input', dir: 'out', default: true, virtual: true, kind: 'line', bus: 'virtual' }),
    dev({ id: 's', name: 'Speakers', dir: 'out', kind: 'speakers' }),
    dev({ id: 'h', name: 'Headset', dir: 'out', kind: 'headset' }),
  ];
  const s = suggest(list);
  assert.equal(s.a1.id, 's');
  assert.equal(s.a2.id, 'h');
});

test('the default real output wins', () => {
  const s = suggest([dev({ id: 'a', dir: 'out', kind: 'speakers' }), dev({ id: 'b', dir: 'out', kind: 'headphones', default: true })]);
  assert.equal(s.a1.id, 'b');
  assert.equal(s.a2, null);
});

test('microphone: default input, virtual ones and other APIs are ignored', () => {
  const s = suggest([
    dev({ id: 'c', dir: 'in', virtual: true, default: true }),
    dev({ id: 'm', dir: 'in', kind: 'microphone' }),
    dev({ id: 'x', dir: 'in', api: 'mme', kind: 'microphone' }),
  ]);
  assert.equal(s.mic.id, 'm');
});

test('nothing found → nothing proposed', () => {
  const s = suggest([]);
  assert.deepEqual([s.a1, s.a2, s.mic], [null, null, null]);
});

test('description joins name, kind and connector', () => {
  assert.equal(describeDevice({ name: 'Mic', kind: 'microphone', bus: 'usb' }, (k) => k.toUpperCase(), (b) => b), 'Mic · MICROPHONE · usb');
  assert.equal(describeDevice({ name: 'X', kind: '', bus: '' }, () => '', () => ''), 'X');
});
