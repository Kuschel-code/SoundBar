# SoundBar

Virtual audio mixer for Windows 10/11 with optional virtual drivers – the feature set of Voicemeeter Potato + VB-Cable A–D + Hi-Fi Cable, but every count, every range and every feature can be set freely and switched off. Extra features come as **apps** from GitHub and are installed, updated and configured with one button in the **App Manager**. The interface is in English; the **language pack** app adds 30 more languages. A complete rewrite with no code from the old version.

SoundBar was developed with AI assistance from **Anthropic Claude Opus 5.5** using **Claude Code**.

## System requirements

- **Windows (x64).** The installer requires Windows 10 version 2004 (build 19041) or later, or Windows 11.
- **Desktop interface.** The SoundBar window requires the Microsoft Edge WebView2 Runtime.
- **Per-app audio capture.** Windows 11 is the target for capturing individual programs via `(App)` inputs. Microsoft documents OS build 20348 as the minimum for process loopback. SoundBar's per-app capture on Windows 10 still needs verification. [Microsoft process loopback requirements](https://learn.microsoft.com/en-us/windows/win32/api/audioclientactivationparams/ns-audioclientactivationparams-audioclient_process_loopback_params)
- **Python.** Python 3.11 or newer is a development-only dependency for model generation and Python-based checks.

## Status: 1.0.0-alpha.16

Get **SoundBar-Setup-1.0.0-alpha.16.exe** from the [1.0.0-alpha.16 release](https://github.com/Kuschel-code/SoundBar/releases/tag/v1.0.0-alpha.16).
The first start shows a welcome screen: language (the Language Pack is downloaded), and a look at your PC (which connector has which device). SoundBar can capture audio directly and use a separate installation of the free **VB-CABLE** (vb-audio.com) as a virtual microphone (Discord, OBS …). SoundBar's own driver `sbaudio.sys` is optional and runs only in Windows test mode.

| Phase | Content | State |
|---|---|---|
| 1 | Architecture, data model, App Manager, translations, release tooling | done |
| 2 | Engine: WASAPI, MME and DirectSound devices, clock master A1, resampler + drift control, mixer, control protocol, web UI, window, App Manager | done, incl. ASIO |
| 3 | Driver `sbaudio.sys`: 8 cables + Hi-Fi cable (8 ch, 8–384 kHz), helper, Device Checker ([docs/driver.md](docs/driver.md)) | optional (Windows test mode); without it SoundBar uses app capture and VB-CABLE; virtual ASIO (`soundbar_asio64.dll`) and ASIO Bridge built |
| 4 | Channel DSP: EQ, 3-band EQ, compressor, gate, limiter, pan, Intellipan, voice modeler, karaoke, bus modes | done |
| 5 | Reverb, multitap delay, multiband compressor, FX1/FX2, recorder (WAV, BWF, AIFF, FLAC, MP3), VBAN audio, text, MIDI, serial, video | done |
| 6 | MIDI learn + feedback, macro buttons, global hotkeys, volume keys, remote DLL, web remote with pairing, MQTT + Home Assistant | done |
| 7 | Installer, welcome screen, driver task, profiles, updates, release pipeline | done – interface in 31 languages; all texts complete in English, German, Spanish, French, Portuguese, Italian, Russian, Chinese and Japanese |

### Apps (App Manager)

The catalog plans 22 apps ([docs/app-catalog.md](docs/app-catalog.md)). Nothing is installed without a click; removing an app deletes it from the PC.

| App | State |
|---|---|
| Language Pack | published |
| Voice Tools, Ducking, Loudness, Headphones (crossfeed, AutoEQ), Bass Shaker, Scenes, A/B Compare, App Routing, Analyzer, Replay Buffer, Auto Latency, Soundboard (WAV), Noise Filter (spectral), Voicemeeter Import (best effort), virtual surround in Headphones | built in 1.0.0-alpha.9 – alpha.12 as feature packs: the code is part of SoundBar, installing the package switches it on |
| Macro Buttons, Device Checker, ASIO Bridge, Web Remote, MQTT, VBAN Video | built into SoundBar (shown as "Built in") |
| VST3 Plug-ins (needs a plug-in host with its own windows – not started) |

**Updates:** At every start SoundBar looks for a newer version and, in the default mode "install automatically", installs it at once (once per version; Settings → Updates → Mode changes this). Settings → Updates → "Download and install" replaces SoundBar in place (the installer runs silently, asks once for administrator approval, and SoundBar starts again). Your settings, recordings folder choice, installed apps and the welcome screen choice stay: they live in your user profile, not in the program folder.

**Testing on Windows.** GitHub Actions built and tested this release. Testing on physical Windows hardware is pending. Start menu → *SoundBar Self-test* checks the installation, driver, ASIO and engine, plays a test tone, listens to the microphone and writes `SoundBar-Selftest-<date>.txt` to the desktop. Please attach that file to bug reports. [Windows test checklist](docs/windows-session-prompt.md)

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
git tag v1.0.0-alpha.6
```

```bash
git push origin v1.0.0-alpha.6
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

## Notices

ASIO is a trademark and software of Steinberg Media Technologies GmbH. SoundBar uses the ASIO SDK under Steinberg's licence; the SDK is not part of this repository.
