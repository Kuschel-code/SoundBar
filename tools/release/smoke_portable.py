#!/usr/bin/env python3
"""Start an extracted package and exercise its local HTTP and audio control path."""

import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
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
                    assert request('command', name='shutdown')['ok']
            assert process.wait(timeout=10) == 0
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)


if __name__ == '__main__':
    main()
