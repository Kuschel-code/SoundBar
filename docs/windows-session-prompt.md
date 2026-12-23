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
- Check that Spotify, Chrome and Discord appear in the device list while idle. Test capturing each program on Windows 11. Microsoft documents [process loopback from build 20348](https://learn.microsoft.com/en-us/samples/microsoft/windows-classic-samples/applicationloopbackaudio-sample/).
- Settings are split into categories (`ui/js/settings.js`).
- All languages appear under Settings → General → Language once the Language Pack is installed (choose a language on the welcome screen or install it in the App Manager; the package in `bundled-apps/` also works offline).
- Audio path: bus A1 plays through my speakers; virtual microphone through VB-CABLE (bus B1 → "CABLE Input").

Important rules: never touch or print the private release key; no downloads without asking me; ask before anything that publishes (releases, tags).

## Checklist for 1.0.0-alpha.8 (things the CI cannot test)

1. **Echo:** capture Spotify on an input (device "Spotify.exe (App)") and play it. It must be heard once (through A1), not twice. SoundBar mutes Spotify's own session; if the capture then goes silent for 3 s it unmutes again by itself. Check both cases and check that Spotify is not left muted in the Windows volume mixer after quitting SoundBar (`engine/src/app_capture.cpp`, `SessionMuter`).
2. **Programs list:** Settings → Devices lists installed programs (Start menu, App Paths, uninstall entries) under "Programs", running ones first. Choosing a program that is not running must start capturing as soon as it starts.
3. **Ports:** devices show kind and connector (Speakers · Built-in, Headset · USB, …). On first start A1 = real speakers/headset (never Voicemeeter/VB-CABLE), input 1 = real microphone. `ui.welcome_done` = false shows the welcome screen again.
4. **Packages:** the installer bundles the Language Pack. For a downloadable app, check that it starts as available, installs from the App Manager, and removes its entire folder under `%LOCALAPPDATA%\SoundBar\apps`. Installing it again should download a fresh copy.
5. **Recordings:** default folder is `<install dir>\Recordings` and writable without admin rights; Settings → Recorder → Browse opens the Windows folder dialog.
6. **Now playing:** check that the cover, title, artist and progress follow the playing media session (`engine/src/now_playing.cpp`, needs Windows 10 1809+). The current console placement is covered in item 21.

## Checklist for 1.0.0-alpha.9 (apps)

1. App Manager → install **Voice Tools**: the channel details ("Details" → channel → more) show De-esser, Expander, Exciter, Saturation with an On switch each. Speak or play sibilant material and check that the effects are audible and clean (no clicks when switching).
2. **Ducking:** music on one channel, microphone on another; set the trigger channel; the music must drop while you speak.
3. **Loudness:** buses show LUFS next to the fader; "Loudness normalization" on a channel moves its level slowly towards the target.
4. **Headphones:** Settings → Audio engine → Headphones: crossfeed on a bus; AutoEQ import of a text file from autoeq.app.
5. **Bass Shaker:** set a bus type to "Bass shaker" and check that only the low frequencies arrive.
6. **Scenes:** save the mixer as a profile, change levels, recall with the console scenes bar; the levels must glide over the crossfade time (Settings → General → Scenes), not jump.
7. **Updates:** Settings → Updates → "Check now" against GitHub; with a newer release the badge appears in the top bar and "Download and install" verifies and starts the installer.
8. Remove an app again: its folder in `%LOCALAPPDATA%\SoundBar\apps` must be gone.
9. **Analyzer** (needs the Analyzer app, 1.0.0-alpha.10): the Analyzer page shows the spectrum of a bus while audio plays, with peak hold and a spectrogram.

## Checklist for 1.0.0-alpha.11

10. **Replay Buffer:** install the app; play something on A1; the recorder bar has "Replay Buffer: Save"; the file (FLAC by default) lands in the recordings folder and holds the last seconds.
11. **Auto Latency:** Settings → Devices → Auto Latency, pick A1, press Start with a short test time (e.g. 5 s): the list shows the buffers with dropouts; the suggestion can be applied. While it runs, the normal audio must not glitch.

## Checklist for 1.0.0-alpha.12

12. **Soundboard:** install the app; the Soundboard page appears. With "Settings" on, pick a WAV file for a pad (Browse); click the pad: the sound plays through the **last virtual channel**, so route that channel to A1/B1. Check modes (restart, hold, loop), fades and the stop button. On alpha.21 or later, import MP3 and FLAC, preview the selected pad, and try a global shortcut including hold mode. Remove and reinstall the Soundboard package and confirm that imported clips are removed while source files remain.
13. **Noise Filter:** channel details → Noise Filter on: fan/hiss noise should go down, speech should pass (about 11 ms delay).
14. **Virtual surround:** Headphones app → on a bus with 6 or 8 channels switch "HRTF" on: the 5.1/7.1 signal becomes stereo with spatial impression. Only the built-in head model; SOFA files are not read.
15. **Voicemeeter Import:** Settings → General: choose a Voicemeeter settings XML; see how many assignments were taken over. If the real file format differs, send me a file.

## Checklist for 1.0.0-alpha.13

16. **Console:** the channels stand side by side from left to right (inputs, then outputs); clicking a channel opens its settings on the right (device, output assignment, level, pan, gate/compressor, EQ, tools). Clicking an output opens device, level, mono, mode, limit, delay.
17. **In-place update:** from alpha.12 or later, Settings → Updates → "Check now" → "Download and install": one Windows approval prompt, no wizard, SoundBar restarts by itself and keeps all settings (check `%LOCALAPPDATA%\SoundBar\state` is untouched and the welcome screen does not come back). The silent run and the `/update=1` restart are in `installer/soundbar.iss` and `engine/src/updater.cpp`.

## Checklist for 1.0.0-alpha.14

18. **Update at every start:** with a newer release on GitHub, starting SoundBar (about 4 s after the engine starts) downloads, verifies and runs the installer silently (one Windows approval), SoundBar restarts on the new version and keeps its settings. It tries each version only once (`%LOCALAPPDATA%\SoundBar\downloads\auto-update-tried.txt`); Settings → Updates → Mode = notify/off turns it off.

## Checklist for 1.0.0-alpha.15

19. **One console design:** every track is a row from left to right: picture on the left (cover and title of what plays when the track is fed from a program such as Spotify, otherwise a letter badge), name, horizontal level bar with the fader on it, M/S. Clicking a row shows its settings on the right. The design choice is gone from the welcome screen and the settings.
20. **Search in the device picker:** the device list of a track has a search box; typing "spot" finds Spotify among the programs.

## Checklist for 1.0.0-alpha.16

21. **What plays sits next to the track:** a track fed from a program shows the cover, title, artist and progress on its left while media plays.
22. **Equalizer:** large curve with a numbered handle per band (drag = frequency/gain, wheel = Q, double-click = band on/off), a strip with the six bands, and big sliders for frequency, gain and Q of the selected band.
23. **Search list:** the device search list shows every entry in full (no dots, nothing on top of each other), programs grouped below the devices.

## First-run and App Manager follow-up

- Reset `ui.welcome_done` and launch SoundBar. Confirm that language selection opens directly and that keyboard focus is on the language selector.
- With the network disconnected and a fresh profile, choose a bundled language. Confirm that SoundBar uses it. Pick real devices for A1, A2 and the first input, then confirm that the mixer uses those selections after a restart. Choose A2 as the new A1 and confirm the duplicate is cleared.
- Start Spotify, pause it and resume. Check that the selected input keeps the cover and paused time, then advances again on resume. Change songs and check that the new artwork belongs to the new title. Try a second program to see how Windows chooses the active media session.
- In the App Manager, check the available package entries and the separate Built in filter. For downloadable packages, check the in-progress state, then install, turn off, turn on and remove. Confirm that the Analyzer, Soundboard and DJ tabs follow their enabled state. Repeat offline with the bundled Language Pack and DJ Decks. Voicemeeter Import is a feature pack and needs a real settings XML for its mapping check.

## Checks for current main

- Install DJ Decks. On the DJ tab, drop an MP3 on Deck A and load a WAV or FLAC on Deck B. Play both decks, check BPM and the crossfader, then select and listen to a different output bus. Switch to the console and check the DJ titles and level. Disable the app during playback and confirm the audio, tab and track disappear. Remove and reinstall it, then load a new track.
- Record audible audio from an output bus. The cassette reels turn during recording and playback. Stop, play the saved take in the cassette, pause, then record again with the same filename pattern. Both audio files should remain in the folder.
- Check that the program icon is beside the meter on the right. Physical inputs have no app icon. If Windows identifies only the browser for a YouTube tab, the browser icon appears.
- Play two programs with Windows media controls on different input tracks. Both tracks should keep their own titles and covers while they play. Pause one program and check that its progress stops while the other program continues.


## Track, ASIO and recording checks

- Open **Matrix**. Enable and disable an input-to-bus crossing, change its level, and confirm the same route in the track inspector. Filter inputs and outputs, then switch away and back. On a small window, scroll the table and check that the row and column headings stay visible.
- Add a microphone, an application, a hardware output and a virtual output with **Add track**. With the pointer
  handle or Alt+Up/Down, move an output above an input. Restart SoundBar and check that the order and existing
  device and bus assignments are restored. An added track keeps its ID when it moves.
- In a track's **⋯** menu, rename it, change its device and duplicate it. The duplicate starts muted. Remove
  the original, verify it no longer sends audio, restart SoundBar, then use **Undo removal** and verify its
  original device and routes are restored.
- Select an input that feeds several outputs. Compare the raw input, pre-fader and post-fader meters in
  **Signal path**. Mute the strip and verify the raw and pre-fader meters still work. Disconnect one output,
  then confirm the other remains visible and the disconnected output is flagged. Open **Device check** on an
  active endpoint and verify the matching device is selected.
- Assign two different installed virtual audio cables to separate B buses. Send audio to one bus at a time and
  verify that Discord and OBS receive only their assigned mixes. Disconnect and reconnect a cable and check the
  other bus keeps its assignment. Use the already-installed signed cables for this check.
- On a physical ASIO interface, patch a strip to a different hardware input, and send A1 and A2 to different
  output channel pairs. Check that the selected channels are audible and the unselected channels are silent.
  Search Settings for “Composite”, verify the corresponding control is focused in **Advanced**, then edit the
  patch and check each mapped channel on a bus set to Composite.
- Open SoundBar Virtual ASIO from multiple DAWs. Verify that each receives B1 and the first virtual input carries
  each DAW's output. Enable **Patch insert** on a strip, choose SoundBar Insert ASIO in a DAW, and route the
  corresponding input/output channel pair through an effect. Check the pre- and post-FX taps and bypass on close.
- In **Settings → Recorder**, arm two inputs, enable **Multitrack** and **Pre-recording**, then wait for the buffer
  to fill. Record and stop. Check that the cassette plays the selected mix, and that both Track files begin at
  the same time and contain only their respective inputs. Check the names under **Saved files**, use
  **Open recordings folder** and confirm the files are there. Compare the recorder's displayed sample rate
  with the engine rate. Enable looping, play the saved take again and record another take with the same filename pattern.
