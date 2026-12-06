# Prompt for continuing on the Windows PC

Open Claude Code on the Windows PC in a folder of your choice and paste everything below the line.

---

I am continuing work on SoundBar (a Windows virtual audio mixer, Voicemeeter-Potato parity). Repository: https://github.com/Kuschel-code/SoundBar (public). Please:

1. `git clone https://github.com/Kuschel-code/SoundBar.git` and read `README.md`, `docs/architecture.md` (sections 3 and 5), `docs/deviations.md` and `docs/driver.md`.
2. I am testing the installed version (Start menu "SoundBar"). Reply to me in German; code, comments and docs stay in English; all UI strings are English with translations in `i18n/` (edit `i18n/ui.toml`, then run `python model/generate.py` – it regenerates `i18n/en.json`; `python model/generate.py --check` must pass).
3. Build locally with Visual Studio 2022 or newer (C++ workload + CMake): `cmake -S . -B build -A x64` and `cmake --build build --config Release`. Tests: `ctest --test-dir build -C Release`. The Steinberg ASIO SDK is fetched by `tools/asio/fetch_sdk.ps1 -Dest <dir>` (do not commit it).
4. Run `tools/selftest/soundbar-selftest.ps1` (or the Start menu entry "SoundBar Self-test"), read the report `SoundBar-Selftest-<date>.txt` on my desktop and fix everything that fails.
5. Work on a branch, open a pull request to `main` with `gh`, and let CI pass. Commit messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`, PR bodies end with `🤖 Generated with [Claude Code](https://claude.com/claude-code)`.

Things I want checked on this PC first:

- The window has a fixed size, no Windows title bar, cannot be resized, and the top bar of the interface drags it (code: `shell/main.cpp`, `ui/js/app.js`).
- Programs such as Spotify, Chrome, Discord appear in the input device list as "<program>.exe (App)" even when nothing plays (`engine/src/app_capture.cpp`), and capturing them works (Windows 10 2004+).
- Settings are split into categories (`ui/js/settings.js`).
- All languages appear under Settings → General → Language (the Language Pack is bundled in `bundled-apps/` and installed at the first start).
- Audio path: bus A1 plays through my speakers; virtual microphone through VB-CABLE (bus B1 → "CABLE Input").

Important rules: never touch or print the private release key; no downloads without asking me; ask before anything that publishes (releases, tags).
