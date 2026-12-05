# SoundBar

Virtual audio mixer for Windows 10/11 with its own virtual drivers – the feature set of Voicemeeter Potato + VB-Cable A–D + Hi-Fi Cable, but every count, every range and every feature can be set freely and switched off. Extra features come as **apps** from GitHub and are installed, updated and configured with one button in the **App Manager**. The interface is in English; the **language pack** app adds 30 more languages. A complete rewrite with no code from the old version.

## Status: 1.0.0-alpha.1

Download: **SoundBar-Setup-1.0.0-alpha.1.exe** under [Releases](https://github.com/Kuschel-code/SoundBar/releases) (Windows 10 2004+ / 11, x64).
The installer asks for the console design (A channel strips, B matrix, C focus) and optionally installs the virtual audio driver.

| Phase | Content | State |
|---|---|---|
| 1 | Architecture, data model, App Manager, translations, release tooling | done |
| 2 | Engine (WASAPI shared, clock master A1, resampler + drift control, mixer, control protocol, web UI, window, App Manager in the engine) | done – MME/DirectSound/KS backends and the updater client in the engine are open |
| 3 | Driver `sbaudio.sys`: 8 WaveRT cables / 16 endpoints, helper for install/remove ([docs/driver.md](docs/driver.md)) | built and test-signed in CI; **Microsoft attestation signing needs the publisher's EV certificate**; virtual ASIO, Hi-Fi cable, Device Checker, ASIO Bridge open (ASIO needs the Steinberg SDK licence) |
| 4 | Channel DSP: EQ, compressor, gate, limiter, pan, delay | done – Intellipan, voice modeler, karaoke open |
| 5 | Reverb, multitap delay, FX sends/returns, recorder (WAV), VBAN audio + text | done – multiband, FX1/FX2, MP3/FLAC, VBAN MIDI/serial/video open |
| 6 | MIDI mapping with learn + feedback, remote DLL (`soundbar_remote64.dll`), web remote with pairing, MQTT + Home Assistant | done – macro buttons and hotkeys come as apps |
| 7 | Installer with design choice and driver task, release pipeline | done – profiles, simple/expert views and the remaining apps open |

What is "open" is tracked in [docs/deviations.md](docs/deviations.md) and the app catalog ([docs/app-catalog.md](docs/app-catalog.md)).

| Part | Where |
|---|---|
| Architecture and decisions | [docs/architecture.md](docs/architecture.md) |
| App Manager, catalog, packages | [docs/apps.md](docs/apps.md), [docs/app-catalog.md](docs/app-catalog.md) |
| Parameters (480) and feature switches (127) | [docs/parameters.md](docs/parameters.md), [docs/features.md](docs/features.md) |
| Translations (31 languages) | [docs/i18n.md](docs/i18n.md), [docs/translations.md](docs/translations.md) |
| Engine, UI, window | [engine/](engine/), [ui/](ui/), [shell/](shell/) |
| Driver and helper | [driver/](driver/), [helper/](helper/), [docs/driver.md](docs/driver.md) |
| Remote API (C) | [sdk/include/soundbar/sb_remote.h](sdk/include/soundbar/sb_remote.h) |
| Deviations and assumptions | [docs/deviations.md](docs/deviations.md) |

## Checks

```bash
python3 model/generate.py --check
```

```bash
python3 -m unittest discover -s model -p "test_*.py"
```

```bash
python3 -m unittest discover -s tools/release -p "test_*.py"
```

C++ core (needs CMake ≥ 3.24, a C++20 compiler and Python ≥ 3.11):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel && ctest --test-dir build --output-on-failure
```

After changing `model/*.toml`, `i18n/ui.toml` or a translation, run the generator without `--check`; it rewrites the references in `docs/` and `i18n/en.json`. After changing the test data, run `python3 tests/data/make_vectors.py`.

## Publishing

SoundBar itself (the version must match `version.json`):

```bash
git tag v1.0.0-alpha.1
```

```bash
git push origin v1.0.0-alpha.1
```

`release.yml` builds on Windows, creates the full package and the delta, signs the manifest and the checksums with minisign and creates the release. Without a tag (started manually) it is a dry run.

An app, for example the language pack:

```bash
git tag app-sb.language-pack-v1.0.0
```

```bash
git push origin app-sb.language-pack-v1.0.0
```

`apps.yml` builds the package, creates the release and renews the signed catalog.

## Development environment notes

- The development machine (Linux) has no C/C++ compiler; CI builds and tests the C++ code and the driver. UI work: `node tools/ui-dev/mock-engine.mjs` serves the UI against a mock engine.
- The project folder is on a network drive that does not support the file permissions git needs. The git data therefore lives locally in `~/.local/share/soundbar/SoundBar.git`; the `.git` file in the project folder points to it. On other machines simply clone from GitHub.
- The secret release key exists only as a GitHub secret and in `~/.config/klangwerk/minisign-release.key` (created before the rename; `tools/release/new_signing_key.py` now uses `~/.config/soundbar/`) – back it up offline. The public part is `keys/soundbar-release.pub`.
