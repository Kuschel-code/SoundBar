# Deviations from the original and documented assumptions

Status: phase 1 (2026-12-05). Updated after every phase.
Parameters with `assume = true` in `model/parameters.toml` belong to section B.

## A. Deliberate deviations

| Topic | Original | SoundBar | Reason |
|---|---|---|---|
| All counts, ranges, rates, buffers | fixed | free (default = original) | core principle of the brief |
| Patch insert channels | the brief says 22 (Banana value) | sum of the input channels; Potato layout 5×2 + 3×8 = **34** | 22 does not fit the Potato layout |
| VBAN sample rate "free value" | table values | only the 21 values of the VBAN rate table | the VBAN header carries an index, not a free rate |
| External FX1/FX2 | only with ASIO on A1 | also WASAPI/KS | brief |
| VAIO on hardware inputs/A buses | license (VAIO extension) | switch, off by default | brief |
| DirectSound | not available | additional API, off by default | brief (section 1) |
| Gate band-pass width | fixed 1.5 octaves | default 1.5, free in expert mode | "everything adjustable" |
| 3-band EQ frequencies, karaoke limits (200/4000 Hz) | fixed | default as in the original, free in expert mode | "everything adjustable" |
| A1 ASIO outputs | always the first 8 | start channel selectable (default 0) | "everything adjustable" |
| Engine "as a service" | – | background process in the user session, not a session-0 service | ASIO, plugin windows, hotkeys, gamepad and tray do not work in session 0 (architecture.md 3.1) |
| Remote DLL | VoicemeeterRemote | own DLL, no drop-in DLL with the same name | no VB-Audio names (brief) |
| DIFx | named in the brief | SetupAPI/newdev + pnputil | Microsoft discontinued DIFx |
| Update framework | Velopack proposed | own updater | architecture.md E4 |
| Extra features | part of the program, only switches | apps on GitHub, installed/updated/configured/removed in the App Manager | client decision (2026-12-05); apps.md |
| Tools Macro Buttons, Device Checker, ASIO Bridge, Voicemeeter import | part of the respective installation | preinstalled apps, updatable and removable separately | the Potato scope stays complete without internet |
| ASIO Bridge | separate program in the Hi-Fi Cable package | app with its own process | one process can practically load only one ASIO driver |
| Soundboard | none (workaround: macro buttons load files into the player) | app `sb.soundboard`: pads on their own channel, cue, recording straight onto a pad, hotkey per pad | client request (2026-12-05) |
| Built in despite being an extra | – | follow sample rate, compact view, device recognition, undo/redo, diagnostics | too closely tied to the engine or the controls for an app |
| Product name | – | **SoundBar** (working title before: KlangWerk); app IDs `sb.*`, packages `.sbapp`, manifest `soundbar-app.json` | client decision (2026-12-05) |
| UI technology | – | plain ES modules instead of Svelte/Vite (architecture.md E2) | no dependencies to download or update, smaller attack surface |
| Console design | one fixed layout | three designs (channel strips, matrix, focus), chosen on the welcome screen at the first start and switchable in the settings | client decision (2026-12-05) |
| Language | – | English base; 30 more languages from the language pack app `sb.language-pack` (docs/i18n.md) | client decision (2026-12-05) |
| Version number | – | the rewrite starts at 1.0.0-alpha.1 (driver 1.0.0.1) | new product name and repository, so no collision with older tags; releases without a manifest are ignored by the updater |
| Virtual devices without a signed driver | own driver | default: app/loopback capture without a driver + VB-CABLE for the virtual microphone (bus B1 → "CABLE Input"); own driver optional (test mode) | a kernel driver needs Microsoft attestation signing, which requires a company EV certificate (publisher decision 2026-12-06: no company) |
| Virtual endpoints (alpha) | VAIO devices switched on and off at runtime | fixed set of 8 cables (16 endpoints) in `sbaudio.sys`; dynamic endpoints follow (architecture.md E3) | a fixed table is far simpler to verify; the engine opens the VAIO sides through WASAPI like any device |
| Cable sample rate | internal rate setting | each side runs at the rate Windows chose for it; different rates on the two sides change the pitch | the alpha has no resampler in the kernel; set both sides to the same rate (default 48 kHz) |
| Helper | Windows service (architecture.md 3.3) | command-line `soundbar-helper.exe` run by the elevated installer | enough for install/remove; the service comes with in-app driver updates |
| MQTT | – | QoS 0, no TLS (local broker) | a local broker in the same network; TLS needs a TLS library in the engine (E8) |
| Macro buttons, hotkeys, Device Checker | apps | built into the engine and UI (page "Macros", settings "Device check"); the app catalog entries stay for later extras | they need the engine's control path and device access directly |
| Kernel streaming (KS) | own API | not separately; WASAPI exclusive covers low-latency direct access | KS streaming duplicates what WASAPI exclusive already does on Windows 10/11 |
| ASIO, virtual ASIO, ASIO Bridge | built in | built with the Steinberg ASIO SDK (licence accepted by the publisher 2026-12-06; the CI downloads the SDK, it is not in the repository). One hardware ASIO driver at a time, with channel maps for input strips and output buses. Up to four virtual ASIO clients share B1 and mix into the first virtual input. The separate Insert ASIO device maps up to eight channels from enabled strips. | The engine clock drives both virtual devices |
| VBAN video | supported | FRAME sub-protocol (VBAN revision 13): the screen as JPG/PNG (GDI capture, WIC encoder, scaled to ≤ 1280 px wide); received frames are shown in the settings | – |
| Recorder MP3 | – | through the Windows Media Foundation encoder (32/44.1/48 kHz, 128–320 kbps) | no own MP3 encoder (patents expired, but an encoder is large); FLAC is our own encoder |

## B. Assumptions (behavior of the original is not publicly documented)

| Topic | Assumption | Can be checked by |
|---|---|---|
| Swift mode | the engine processes in sub-blocks (½ or ¼ of the A1 buffer) with its own timer | comparing latency/CPU with the original |
| "Loopback" for VAIO and cables | without a running engine the driver connects the playback and recording sides directly so apps keep running | behavior of the original with Voicemeeter closed |
| M.C button | available on all channels; as far as we know the original shows it on virtual channels (the brief names hardware channels) | looking at the original |
| Bus modes Left Only / Right Only | remote names `Mode.LeftOnly` / `Mode.RightOnly` assumed | check original 3.x |
| Bus mode coefficients | Mix Down A/B as in the brief, the others per common downmix practice; editable in expert mode | measuring the original |
| Compressor/gate details (ratio, threshold, attack, release, knee, hold) | start values set; the single knob drives a macro: compressor ratio 1 + 0.5 × knob, threshold −10 − 2 × knob dB, 6 dB knee, auto makeup; gate threshold −60 + 5 × knob dB | reading the original defaults |
| EQ cells | start frequencies 80/250/800/2500/6000/12000 Hz, Q 1.41 (shelves 1.0); Voicemeeter type codes unknown | a Voicemeeter XML sample file |
| Limiter type | default "yellow" | original |
| Bit depth of the default formats (VAIO, cables, Hi-Fi, recorder) | 24 bit | original |
| Recorder default | WAV, 24 bit, MP3 192 kbit/s | original |
| Fader mode | default "absolute" | original |
| Voice modeler dry/wet | default 100 % | original |
| Reverb/delay start values, presets "10 × 3" | own presets, start values set | original |
| VBAN video | check the format against the specification in phase 5; start values 10 fps, JPG 75 % | VBAN specification |
| Macro buttons | start with 4 buttons | original |
| Intellipan start view | position | original |
| Intellipan color panel | x = tone tilt (±6 dB around 1 kHz shelves), y = presence (+6 dB at 3 kHz) | listening comparison with the original |
| Intellipan modulation | x = chorus rate (0.2–2 Hz), y = chorus depth | listening comparison with the original |
| Voice modeler formant | spectral tilt of the shifted voice (+12 st ≈ +9 dB above 1.5 kHz); pitch by two crossfaded 50 ms grains | listening comparison with the original |
| Karaoke modes | K-m: mono L−R; K-1: L−R / R−L; K-2: like K-1 plus the centre below the lower limit; Kv: centre removed between the limits | listening comparison with the original |
| Bus modes | Mix Down A = ITU-R BS.775 (−3 dB centre/surround), Mix Down B = surround −6 dB plus LFE; upmixes derive LFE with a 120 Hz low-pass; Left/Right Only copy one side to both; Composite maps individual input channels before or after their faders | measuring the original |
| Multiband compressor | 4 Linkwitz-Riley crossovers (24 dB/oct), per band compressor + limiter + soft distortion; link "adjacent" uses the largest reduction of the neighbours | original |

## C. Open questions for the client

1. **Voicemeeter XML sample files** (Potato, ideally with many changed values) for the import and for the EQ type codes.
2. **EV certificate / Partner Center account** for driver signing – available or planned?
3. **License** of the SoundBar repository (affects e.g. the choice between the Steinberg ASIO SDK license and GPLv3).
4. ~~minisign release key~~ – done (2026-12-05): created with `tools/release/new_signing_key.py`, stored as the GitHub secret `MINISIGN_SECRET_KEY`, public key in `keys/soundbar-release.pub`. **Open:** back up the secret key file offline (on the development machine in `~/.config/klangwerk/`).
5. Confirm the **built-in/app split** – proposal in [app-catalog.md](app-catalog.md).
6. Allow **apps from other publishers** later (own sources)? Technically planned, off by default.
7. **Native-speaker review** of the translations (all languages except English and German were translated without native review; docs/translations.md).
