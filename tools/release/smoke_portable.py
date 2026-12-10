#!/usr/bin/env python3
"""Start an extracted package and exercise its local HTTP and audio control path."""

import argparse
import base64
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import urllib.error
import urllib.request


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('bundle', type=Path)
    ap.add_argument('--alsa', action='store_true', help='exercise the Linux ALSA backend with a software PCM')
    args = ap.parse_args()
    root = args.bundle.resolve()
    contents = root / 'SoundBar.app' / 'Contents'
    macos = contents.is_dir()
    executable = contents / 'MacOS/soundbar-engine' if macos else root / 'bin/soundbar-engine'
    resources = contents / 'Resources' if macos else root
    if macos:
        subprocess.run([contents / 'MacOS/soundbar-window', '--check'], check=True)
    else:
        assert os.access(root / 'bin/soundbar-window', os.X_OK), 'native Linux window launcher missing'
    license_path = Path(__file__).resolve().parents[2] / 'LICENSE'
    assert (resources / 'LICENSE').read_bytes() == license_path.read_bytes(), 'license differs from the repository'
    assert (resources / 'model/params.json').is_file(), 'installed model missing'
    assert (resources / 'ui/js/cassette.js').is_file(), 'cassette interface missing'
    assert list((resources / 'bundled-apps').glob('sb.language-pack-*.sbapp')), 'language package missing'
    assert list((resources / 'bundled-apps').glob('sb.dj-*.sbapp')), 'DJ package missing'
    version = json.loads((resources / 'version.json').read_text(encoding='utf-8'))['app']
    assert version in subprocess.check_output([executable, '--version'], text=True)
    with tempfile.TemporaryDirectory() as work:
        scratch = Path(work)
        state = scratch / 'state'
        control = state / 'control.json'
        env = os.environ.copy()
        if args.alsa:
            config = scratch / 'alsa.conf'
            config.write_text('pcm.!default { type null }\n', encoding='ascii')
            env['ALSA_CONFIG_PATH'] = str(config)
        process = subprocess.Popen([executable, '--no-catalog', '--port', '0', '--api', 'native' if args.alsa or macos else 'null',
                                    '--state-dir', str(state)], env=env)
        try:
            until = time.monotonic() + 15
            while not control.is_file() and time.monotonic() < until and process.poll() is None:
                time.sleep(0.05)
            connection = json.loads(control.read_text(encoding='utf-8'))
            with urllib.request.urlopen(f'http://127.0.0.1:{connection["port"]}/', timeout=4) as page:
                assert b'<title>SoundBar</title>' in page.read()
            with socket.create_connection(('127.0.0.1', connection['port']), timeout=4) as sock:
                with sock.makefile('rwb') as stream:
                    stream.write(f'SBCP/1 {connection["token"]}\n'.encode('ascii'))
                    stream.flush()
                    assert json.loads(stream.readline())['ok']

                    def request(op, **rest):
                        stream.write(json.dumps({'op': op, **rest}).encode('utf-8') + b'\n')
                        stream.flush()
                        return json.loads(stream.readline())

                    status = request('status')
                    assert status['running'] and status['strips'] > 0
                    if args.alsa:
                        assert status['api'] == 'alsa' and status['master']['api'] == 'alsa', status
                        assert status['cycles'] > 0, 'ALSA callback did not run'
                    if macos:
                        assert status['api'] == 'coreaudio', status
                        assert isinstance(request('devices')['devices'], list)
                    assert any(app['id'] == 'sb.language-pack' for app in request('apps')['apps'])
                    language = request('app_install', app='sb.language-pack')
                    assert language['ok'], language
                    pack_dir = scratch / 'apps/sb.language-pack'
                    app = next(app for app in request('apps')['apps'] if app['id'] == 'sb.language-pack')
                    lang_dir = pack_dir / app['installed'] / 'lang'
                    locales = json.loads((lang_dir / 'languages.json').read_text(encoding='utf-8'))['languages']
                    assert len(locales) == 30
                    for locale in locales:
                        code = locale['code']
                        translated = request('i18n', language=code)
                        assert translated['language'] == code, translated.get('problems')
                        assert translated['rtl'] == (locale['direction'] == 'rtl'), code
                        expected = json.loads((lang_dir / f'{code}.json').read_text(encoding='utf-8'))['strings']
                        actual = translated['strings']
                        differences = actual.keys() ^ expected.keys()
                        differences.update(key for key in actual.keys() & expected.keys() if actual[key] != expected[key])
                        assert not differences, (code, len(differences), sorted(differences)[:8])
                    assert request('app_enable', app='sb.language-pack', enabled=False)['ok']
                    assert request('i18n', language='de')['language'] == 'en'
                    assert request('app_enable', app='sb.language-pack', enabled=True)['ok']
                    assert request('i18n', language='de')['language'] == 'de'
                    assert request('app_remove', app='sb.language-pack')['ok']
                    assert not pack_dir.exists()
                    assert request('i18n', language='de')['language'] == 'en'
                    assert request('app_install', app='sb.language-pack')['ok']
                    assert request('i18n', language='de')['language'] == 'de'
                    check_dj(connection, request, scratch)
                    check_soundboard(connection, request, scratch)
                    assert request('command', name='shutdown')['ok']
            assert process.wait(timeout=10) == 0
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)


def check_dj(connection, request, scratch):
    url = f'http://127.0.0.1:{connection["port"]}/dj-addon.js'

    def fetch(expected, authenticated=True):
        target = url + ('?token=' + connection['token'] if authenticated else '')
        try:
            with urllib.request.urlopen(target, timeout=4) as response:
                assert response.status == expected
                return response.read()
        except urllib.error.HTTPError as error:
            assert error.code == expected, error

    assert request('dj', action='status')['error'] == 'app_required'
    fetch(403, authenticated=False)
    fetch(404)
    assert any(app['id'] == 'sb.dj' for app in request('apps')['apps'])
    installed = request('app_install', app='sb.dj')
    assert installed['ok'], installed
    assert b'waveformAndBpm' in fetch(200)
    assert 'sb.dj' in request('status')['apps']

    route = request('dj', action='route', bus=5)
    assert route['ok'] and route['bus'] == 5, route
    strip = route['strip']
    marker = f'strip[{strip}].in.source'
    assert request('get', paths=[marker])['values'][marker] == 'soundbar:dj'
    # Two distinct, continuous signals make the received fader endpoints easy to distinguish.
    frames = 8000 * 8
    for deck, sample in enumerate((b'\x00\x20', b'\x00\x40')):
        transfer = request('dj', action='begin', deck=deck, frames=frames, sample_rate=8000,
                           title=f'Deck {deck + 1}', bpm=120, waveform=[0.6, 0.3])
        assert transfer['ok'], transfer
        ticket = transfer['ticket']
        chunk = base64.b64encode(sample * 4000).decode('ascii')
        for offset in range(0, frames * 2, 4000):
            sent = request('dj', action='chunk', deck=deck, ticket=ticket, offset=offset, pcm=chunk)
            assert sent['ok'], sent
        committed = request('dj', action='commit', deck=deck, ticket=ticket)
        assert committed['decks'][deck]['duration'] == 8

    def wait_for(check):
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            if check():
                return
            time.sleep(0.02)
        raise AssertionError('DJ state did not reach the expected result')

    wait_for(lambda: request('meters').get('dj', {}).get('strip') == strip)
    assert request('dj', action='crossfader', value=-1)['ok']
    for deck in (0, 1):
        assert request('dj', action='play', deck=deck)['decks'][deck]['playing']
    # Level on B1 proves audio reached the chosen native mixer bus.
    wait_for(lambda: -15 < request('meters')['buses'][5][0] < -9)
    assert request('dj', action='crossfader', value=1)['ok']
    wait_for(lambda: request('meters')['buses'][5][0] > -8)
    assert [row['title'] for row in request('meters')['dj']['decks']] == ['Deck 1', 'Deck 2']
    assert request('app_enable', app='sb.dj', enabled=False)['ok']
    assert request('dj', action='status')['error'] == 'app_required'
    wait_for(lambda: 'dj' not in request('meters'))
    fetch(404)
    assert request('app_enable', app='sb.dj', enabled=True)['ok']
    assert all(not row['title'] for row in request('dj', action='status')['decks'])
    assert request('app_remove', app='sb.dj')['ok']
    assert not (scratch / 'apps/sb.dj').exists()
    fetch(404)
    assert request('app_install', app='sb.dj')['ok']
    fetch(200)


def check_soundboard(connection, request, scratch):
    assert request('app_install', app='sb.soundboard')['ok']
    transfer = request('soundboard_import', action='begin', pad=0, frames=2000, sample_rate=8000, title='Demo.mp3')
    assert transfer['ok'], transfer
    ticket = transfer['ticket']
    pcm = base64.b64encode(b'\x00\x20' * 4000).decode('ascii')
    assert not request('soundboard_import', action='commit', ticket=ticket)['ok']
    assert request('soundboard_import', action='chunk', ticket=ticket, offset=0, pcm=pcm)['ok']
    assert request('soundboard_import', action='commit', ticket=ticket)['ok']
    base = 'soundboard.page[0].pad[0].'
    fields = request('get', paths=[base + 'file', base + 'label'])['values']
    wav = Path(fields[base + 'file'])
    assert wav.is_file() and wav.parent == scratch / 'apps/sb.soundboard/clips', wav
    assert fields[base + 'label'] == 'Demo.mp3'
    preview = f'http://127.0.0.1:{connection["port"]}/soundboard-preview?pad=0'
    try:
        urllib.request.urlopen(preview, timeout=4)
    except urllib.error.HTTPError as error:
        assert error.code == 403
    else:
        raise AssertionError('Pad preview was available without the local token')
    req = urllib.request.Request(preview + '&token=' + connection['token'], headers={'Range': 'bytes=0-11'})
    with urllib.request.urlopen(req, timeout=4) as response:
        header = response.read()
        assert response.status == 206 and header[0:4] == b'RIFF' and header[8:12] == b'WAVE'
    assert request('soundboard', action='play', pad=0)['ok']
    assert request('app_remove', app='sb.soundboard')['ok']
    assert not wav.exists()
    assert request('app_install', app='sb.ai-denoise')['ok']
    assert request('app_remove', app='sb.ai-denoise')['ok']


if __name__ == '__main__':
    main()
