import test from 'node:test';
import assert from 'node:assert/strict';

// DOMParser is not in Node: a tiny fake that is enough for the walker (tag, attributes, children).
class El {
  constructor(tag, attrs = {}, kids = []) { this.localName = tag; this._a = attrs; this.children = kids; }
  getAttribute(n) { return n in this._a ? this._a[n] : null; }
  get attributes() { return Object.entries(this._a).map(([name, value]) => ({ name, value })); }
}
const all = (e) => [e, ...e.children.flatMap(all)];
globalThis.DOMParser = class { parseFromString() { const root = new El('settings', {}, [new El('Strip', { index: '0', Gain: '-3', Mute: 'true', label: 'Mic' }), new El('Bus1', { Gain: '2' }), new El('Other', { x: '1' })]); return { querySelector: () => null, getElementsByTagName: () => all(root) }; } };

const { scriptFromXml } = await import('../js/vmimport.js');

test('strips and buses become Voicemeeter-style assignments', () => {
  const { lines } = scriptFromXml('<x/>');
  assert.deepEqual(lines, ['Strip(0).Gain = -3', 'Strip(0).Mute = 1', 'Bus(1).Gain = 2']);
});

test('rejects document type declarations before reading any assignments', () => {
  const result = scriptFromXml('<!DOCTYPE Mixer [<!ENTITY note "Untrusted">]><Mixer/>');
  assert.equal(result.error, 'invalid_file');
  assert.deepEqual(result.lines, []);
});
