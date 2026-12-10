import assert from 'node:assert/strict';
import test from 'node:test';
import { matchesAppFilter } from '../js/apps.js';
import { mediaForDevice, mediaMatchesDevice, mediaPosition } from '../js/nowplaying.js';
import { planDevices, preferredLanguage } from '../js/welcome.js';
import { setCatalog } from '../js/i18n.js';
import { parameterNote, referenceMatches } from '../js/reference.js';

test('media sessions match the intended application and keep their position while paused', () => {
  assert.ok(mediaMatchesDevice('app:spotify.exe', 'SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify'));
  assert.ok(mediaMatchesDevice('app:msedge.exe', 'Microsoft.MicrosoftEdge_8wekyb3d8bbwe!MicrosoftEdge'));
  assert.ok(mediaMatchesDevice('app:chrome.exe', 'Chrome.exe'));
  assert.ok(!mediaMatchesDevice('app:edge.exe', 'MSEdge.exe'));
  assert.ok(!mediaMatchesDevice('loop:spotify.exe', 'Spotify.exe'));
  const media = { duration: 60, position: 11, at: 1000, playing: true };
  assert.equal(mediaPosition(media, 2500), 12.5);
  assert.equal(mediaPosition(media, 65000), 60);
  assert.equal(mediaPosition({ ...media, playing: false }, 2500), 11);
});

test('tracks keep the matching media source when another program starts playing', () => {
  const spotify = { app: 'Spotify.exe', title: 'Song', playing: false };
  const opera = { app: 'OperaGX', title: 'Video', playing: true };
  const otherSpotify = { app: 'SpotifyAB.SpotifyMusic_demo!Spotify', title: 'Next song', playing: true };
  assert.equal(mediaForDevice('app:spotify.exe', [opera, spotify]), spotify);
  assert.equal(mediaForDevice('app:opera.exe', [spotify, opera]), opera);
  assert.equal(mediaForDevice('app:spotify.exe', [spotify, opera, otherSpotify]), otherSpotify);
  assert.equal(mediaForDevice('wasapi:line-in', [spotify, opera]), null);
});

test('the setup suggests real devices and keeps saved assignments visible', () => {
  const device = (id, dir, kind, extra) => ({ id, dir, kind, api: 'wasapi', ...extra });
  const lookup = new Map([['bus[1].out.device', 'saved-out']]);
  const ctx = {
    store: { get: (key, fallback) => lookup.get(key) ?? fallback }, counts: { strips: 1, buses: 2 },
    devices: [device('virtual', 'out', 'line', { virtual: true, default: true }), device('speaker', 'out', 'speakers'),
      device('headset', 'out', 'headset'), device('mic', 'in', 'microphone')],
  };
  const plan = planDevices(ctx);
  assert.deepEqual(plan.map((r) => [r.key, r.value]), [
    ['bus[0].out.device', 'speaker'], ['bus[1].out.device', 'saved-out'], ['strip[0].in.device', 'mic'],
  ]);
  assert.deepEqual(plan[0].options.map((d) => d.id), ['speaker', 'headset']);
  assert.ok(plan[1].options.some((d) => d.id === 'saved-out'));
});

test('App Manager filters keep built-ins separate and show installed apps with updates', () => {
  assert.ok(matchesAppFilter({ state: 'update' }, 'installed'));
  assert.ok(matchesAppFilter({ state: 'update' }, 'updates'));
  assert.ok(!matchesAppFilter({ state: 'builtin' }, 'installed'));
  assert.ok(matchesAppFilter({ state: 'builtin' }, 'builtin'));
  assert.ok(matchesAppFilter({ state: 'available', busy: true }, 'available'));
});

test('setup resolves regional locales against the packaged language index', () => {
  const options = ['en', 'de', 'pt-BR', 'zh-Hans', 'zh-Hant', 'fil'].map((code) => ({ code }));
  assert.equal(preferredLanguage(options, ['de-AT']), 'de');
  assert.equal(preferredLanguage(options, ['zh-TW']), 'zh-Hant');
  assert.equal(preferredLanguage(options, ['pt-PT']), 'pt-BR');
  assert.equal(preferredLanguage(options, ['tl-PH']), 'fil');
  assert.equal(preferredLanguage(options, ['invalid_tag', 'xy', 'de-DE']), 'de');
});

test('reference search combines tokens and folds Latin accents', () => {
  assert.ok(referenceMatches('equaliseur param.strip freq', 'fréq Équal'));
  assert.ok(!referenceMatches('equaliseur param.strip freq', 'freq gain'));
});

test('parameter notes use the installed language and fall back for an older engine', (t) => {
  const document = globalThis.document;
  globalThis.document = { documentElement: {} };
  t.after(() => {
    setCatalog({});
    globalThis.document = document;
  });
  const entry = { id: 'strip[].in.source', description: 'Source selected for this input.' };
  assert.equal(parameterNote(entry), entry.description);
  setCatalog({ language: 'de', strings: { 'param.strip[].in.source.note': 'Quelle für diesen Eingang.' } });
  assert.equal(parameterNote(entry), 'Quelle für diesen Eingang.');
  assert.equal(parameterNote({ id: 'ui.scale' }), undefined);
});
