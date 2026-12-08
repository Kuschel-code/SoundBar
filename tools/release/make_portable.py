#!/usr/bin/env python3
"""Package the CMake install tree as a Linux archive or a signed local macOS app."""

import argparse
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def bundle_mac(stage: Path, folder: Path, version: str) -> Path:
    app = folder / 'SoundBar.app'
    contents = app / 'Contents'
    resources = contents / 'Resources'
    binaries = contents / 'MacOS'
    binaries.mkdir(parents=True)
    shutil.copytree(stage, resources)
    (resources / 'bin' / 'soundbar-engine').rename(binaries / 'soundbar-engine')
    (resources / 'bin' / 'soundbar-window').rename(binaries / 'soundbar-window')
    with (contents / 'Info.plist').open('wb') as info:
        plistlib.dump({
            'CFBundleName': 'SoundBar',
            'CFBundleDisplayName': 'SoundBar',
            'CFBundleExecutable': 'soundbar-engine',
            'CFBundleIdentifier': 'com.kuschelcode.soundbar',
            'CFBundlePackageType': 'APPL',
            'CFBundleShortVersionString': version.split('-', 1)[0],
            'CFBundleVersion': version.split('-', 1)[0],
            'LSMinimumSystemVersion': '12.0',
            'NSMicrophoneUsageDescription': 'SoundBar uses your microphone when you route it to a mixer channel.',
        }, info)
    subprocess.run(['/usr/bin/lipo', str(binaries / 'soundbar-engine'), '-verify_arch', 'arm64', 'x86_64'], check=True)
    subprocess.run(['/usr/bin/lipo', str(binaries / 'soundbar-window'), '-verify_arch', 'arm64', 'x86_64'], check=True)
    subprocess.run(['/usr/bin/codesign', '--force', '--deep', '--sign', '-', str(app)], check=True)
    subprocess.run(['/usr/bin/codesign', '--verify', '--deep', '--strict', str(app)], check=True)
    return app


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--platform', choices=['linux-x64', 'macos-universal'], required=True)
    ap.add_argument('--stage', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    args = ap.parse_args()
    stage, out = args.stage.resolve(), args.out.resolve()
    for name in ['bin/soundbar-engine', 'model/params.json', 'ui/index.html', 'lang/en.json']:
        if not (stage / name).is_file():
            ap.error(f'missing installed file: {stage / name}')
    version = json.loads((stage / 'version.json').read_text(encoding='utf-8'))['app']
    out.mkdir(parents=True, exist_ok=True)
    recipe = ROOT / 'installer' / 'portable'
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work) / 'SoundBar'
        folder.mkdir()
        shutil.copy2(recipe / 'README.txt', folder)
        if args.platform == 'macos-universal':
            bundle_mac(stage, folder, version)
            asset = out / f'SoundBar-{version}-macos-universal.zip'
            subprocess.run(['/usr/bin/ditto', '-c', '-k', '--keepParent', str(folder), str(asset)], check=True)
        else:
            shutil.copytree(stage, folder, dirs_exist_ok=True)
            launcher = folder / 'SoundBar'
            shutil.copy2(recipe / 'SoundBar', launcher)
            launcher.chmod(0o755)
            asset = out / f'SoundBar-{version}-linux-x64.tar.gz'
            with tarfile.open(asset, 'w:gz') as archive:
                archive.add(folder, arcname='SoundBar')
    print(asset)


if __name__ == '__main__':
    main()
