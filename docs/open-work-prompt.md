# Prompt: what is still open in SoundBar

Paste everything below the line into Claude Code on the Windows PC (folder of your choice, `gh` logged in, Visual Studio 2022+ with the C++ workload, CMake, Python 3.11+).

---

I am continuing work on **SoundBar** (a Windows virtual audio mixer with Voicemeeter-Potato parity), repository https://github.com/Kuschel-code/SoundBar (public). Find the current published installer in [SoundBar releases](https://github.com/Kuschel-code/SoundBar/releases). Reply to me in **German**; code, comments, docs and all UI strings stay in **English** (texts live in `i18n/ui.toml`; run `python model/generate.py` after changing it, then `python model/generate.py --check` must pass; new strings need translations in `i18n/<code>.json` for all 30 languages, German is mandatory).

## 0. Orientation (do this first)

1. `git clone https://github.com/Kuschel-code/SoundBar.git` and read `README.md`, `docs/architecture.md` (sections 3 and 5), `docs/deviations.md`, `docs/apps.md`, `docs/driver.md`, `docs/windows-session-prompt.md` (the Windows test checklist, items 1–23), `docs/design/README.md`.
2. Build: `cmake -S . -B build -A x64` then `cmake --build build --config Debug` (and once `--config Release`). Tests: `build\tests\Debug\sb_tests.exe`. The Steinberg ASIO SDK is fetched by `tools/asio/fetch_sdk.ps1 -Dest <dir>` (set `SB_ASIO_SDK`; never commit the SDK; ask me before downloading anything).
3. Layout in short: `core/` (portable DSP, mixer, params, protocol), `engine/` (Windows engine: WASAPI/MME/DS/ASIO, app capture, soundboard, replay, updater, …), `ui/` (plain ES modules served by the engine, `ui/js/*.js`), `shell/` (WebView2 window `soundbar.exe`), `driver/` (optional kernel driver), `installer/soundbar.iss`, `apps/<id>/` (app package sources), `model/` (data model TOML → generated docs/strings), `tools/ui-dev/mock-engine.mjs` (UI preview without Windows: `node tools/ui-dev/mock-engine.mjs`, then http://127.0.0.1:41899/?token=dev).
4. Working rules: branch + pull request to `main` with `gh`, CI must be green (Linux GCC, Linux ASan/UBSan, Windows MSVC, driver, model/translations, UI). Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`, PR bodies end with `🤖 Generated with [Claude Code](https://claude.com/claude-code)`. **Never touch or print the private release key** (`~/.config/klangwerk/minisign-release.key` on the other machine; the test key `tests/data/test.key` is public on purpose). **Ask me before** anything that publishes: tags, releases, app packages (tag `app-<id>-v<version>` → `.github/workflows/apps.yml`; push app tags ONE AT A TIME and wait for each run, the workflow group cancels pending runs), downloads, installing drivers.

## 1. Verify on this Windows PC (highest priority)

Nothing of alpha.5–alpha.16 has ever been run on real hardware by the developer; only CI built and tested it.

1. Install the newest `SoundBar-Setup-<version>.exe` from the GitHub releases (do not lower the driver option: the driver stays off, SoundBar works without it). Run the Start menu entry **SoundBar Self-test**, read `SoundBar-Selftest-<date>.txt` on the desktop, fix every failure.
2. Work through **every item of `docs/windows-session-prompt.md` (1–23)**, one by one, in the running app. For each: say whether it works; if not, find the cause in the code, fix it, add a test where the logic is testable without Windows. The most important ones:
   - **Echo:** capture Spotify as an input ("Spotify (App)"); it must be heard once. `engine/src/app_capture.cpp` (`SessionMuter`, `AppCaptureDevice`) mutes the original session and un-mutes it if the capture goes silent. Check that Spotify is not left muted after quitting SoundBar; consider un-muting on engine start for sessions it muted before a crash.
   - **Programs list:** installed programs (Start menu, App Paths, uninstall entries) appear in the device search of a track, running ones first; a program that is not running is captured as soon as it starts.
   - **Port analysis / first start:** choose a language, then confirm or change the suggested devices. A1 defaults to real speakers or a headset and input 1 to a real microphone when available. Reset with parameter `ui.welcome_done = false`.
   - **Console:** one design, every track a row from left to right (picture of what plays, name, horizontal level bar with fader, M/S); clicking a track shows its settings on the right; device search list readable (no dots, nothing overlapping).
   - **What plays:** tracks fed from a program show cover, title, artist, progress (Windows System Media Transport Controls, `engine/src/now_playing.cpp`). Check that two simultaneous Windows media sessions keep their own title and cover on the matching tracks. Check the program icon beside each meter, including for programs without a media session.
   - **Updates:** Settings → Updates; at every start SoundBar checks GitHub and in mode "auto" installs silently (`/SILENT /CLOSEAPPLICATIONS /update=1`, one UAC prompt, SoundBar restarts, settings in `%LOCALAPPDATA%\SoundBar\state` stay; each version only once via `downloads\auto-update-tried.txt`). Test with a real newer release (ask me before creating one).
   - **Recordings:** default `<install dir>\Recordings` writable without admin (installer `[Dirs]` with `users-modify`), Browse button (`shell/main.cpp` `pick_folder`/`pick_file`).
   - **Packages:** nothing is installed at first start; Remove deletes `%LOCALAPPDATA%\SoundBar\apps\<id>`; installing again downloads again; uninstalling SoundBar removes the apps folder.
   - **Apps** (install each in the App Manager and use it): Voice Tools, Ducking, Loudness, Headphones (crossfeed, AutoEQ import, virtual surround), Bass Shaker, Scenes (crossfade), A/B Compare, App Routing, Analyzer, Replay Buffer, Auto Latency, Soundboard (WAV plus WebView import), Noise Filter, Voicemeeter Import.
   - **Equalizer page:** drag handles, wheel = Q, sliders, per-track EQ on inputs and buses.
   - **Window:** fixed size, no title bar, top bar drags, minimize/close buttons, DPI changes.
3. Audio path: A1 plays through the real speakers; virtual microphone via the free VB-CABLE (bus B1 → "CABLE Input") — ask me before downloading/installing VB-CABLE.

## 2. The rare Windows crash (unexplained)

The Windows CI job (`C++ core (Windows, MSVC)`, Debug build, tests run 3×) sometimes dies in `sb_tests.exe`: "Engine with null devices: control server end to end" → `SIGSEGV - Stack overflow` or MSVC `vector erase iterator outside range` (exit 0xc0000409). 15 repeats of that test in CI and the Linux ASan/UBSan job found nothing. The stdout of doctest is buffered, so the crash can be in any test after the last printed one.

Do: reproduce locally (`for /L %i in (1,1,100) do build\tests\Debug\sb_tests.exe --test-case="Engine with null devices*"`), then use WinDbg/cdb (`cdb -g -G`), Application Verifier (heap + handles) or `_CrtSetDbgFlag` to get the stack of the failing thread. Suspects: threads of the engine (saver, hotkeys `WH_KEYBOARD_LL`, MIDI `winmm`, VBAN, MQTT, `Updater`, `NowPlaying`, `AutoLatency`, scene-fade thread), the control server's detached connection threads (`engine/src/server.cpp`) that reference the server after `stop()`, shared `nlohmann::json` objects touched from two threads (`Server::devices_`, `latency_state_`, macros), the `Mixer::Program` retire/garbage logic (`core/src/mixer.cpp`), stack size of `Engine` (it is now heap-allocated in that test). Fix the cause, keep a regression test, then remove the diagnostic CI step "Engine test, 15 repeats" if it is no longer needed.

## 3. Not built yet (in priority order)

1. **VST3 plug-ins** (`sb.vst3-host`, feature `fx.vst3`, parameter `plugin`): insert VST3 plug-ins per channel and bus with their own plug-in windows. Use the VST3 SDK (now MIT/Apache; fetch like the ASIO SDK in CI, do not commit it; ask me first). Needed: module loading (`IPluginFactory`), `IComponent`/`IAudioProcessor` with the mixer's block size and sample rate, processing on the mix thread without allocation (preallocate buffers, bypass on error), parameter automation through the existing parameter store, state save/load, an `IPlugView` hosted in a Win32 window created by `shell/` (message from the UI like `pick-file`), plug-in scan folders, crash isolation as far as possible. Build it as an engine module or inside the engine; make it a feature pack app like the others (`apps/sb.vst3-host/`, model entry already exists, change components to what you build and run `model/generate.py`).
2. **Soundboard extras:** FLAC/MP3/OGG files (decoder), per-pad hotkeys (reuse the global hotkeys in `engine/src/hotkeys.cpp`; the removed features were `rec.soundboard_keys/cue/rec` — re-add them to `model/features.toml` + `model/parameters.toml` when built), cue bus, recording a pad from a channel, more than one page, level matching by integrated LUFS (currently peak).
3. **Neural noise filter:** replace/extend the spectral `NoiseFilter` (`core/src/dsp_tools.cpp`) with RNNoise (BSD) — model weights must be fetched/built reproducibly in CI, not committed as a blob without asking.
4. **HRTF with SOFA files:** `Hrtf` (`core/src/dsp_tools.cpp`) uses a head model only; read SOFA (NetCDF/HDF5) and apply the room amount.
5. **Voicemeeter Import:** the file format was guessed (`ui/js/vmimport.js`). Get a real Voicemeeter settings XML from me, map the real attribute names (the data model has `vm = "…"` names per parameter), add tests with the sample.
6. **Smaller items:** Replay Buffer hotkey/macro button; Replay/Analyzer for more than 16 buses; true-peak in the Loudness app (summary promised it earlier); Voicemeeter-style per-app volume UI; documentation of every app in `docs/`.
7. **Optional own kernel driver** (`driver/`): only for test-signed use; Microsoft attestation signing needs a company, which I do not have — do not try to change that.

## 4. CI / release housekeeping

- The CI run on the old tag `app-sb.scenes-v1.0.0` is red (it ran on a commit from before the fixes). Either leave it or publish `app-sb.scenes-v1.0.1` from current `main` (add a `## 1.0.1` section to `apps/sb.scenes/CHANGELOG.md` first; ask me before tagging).
- After each change: `python model/generate.py --check`, `python -m unittest discover -s model -p "test_*.py"`, `node --test ui/tests`, `ctest --test-dir build -C Debug`. UI changes: check them with the mock engine in a browser.
- Releases: version in `version.json`, tag `v<version>` triggers `.github/workflows/release.yml` (installer + signed manifest). Language pack `apps/sb.language-pack` must get a new version (`CHANGELOG.md` top entry = bundled version) whenever strings change; publish it like the other apps. Ask me before every tag.
- Keep `README.md` (status table, app table) and `docs/windows-session-prompt.md` (checklists) honest and current.

## 5. How to report

After each block: what you tested on this PC, what failed, what you changed (with the pull request link), and what still needs me. If something cannot be done without a decision from me (downloads, publishing, hardware I must plug in), ask exactly once with the concrete choices.
