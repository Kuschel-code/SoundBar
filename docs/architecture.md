# SoundBar – Architecture

Status: 2026-12-06 · version 1.0.0-alpha.6 · phases 1–7 implemented as an alpha (README.md lists what is open)
Status: **approved and implemented**; deviations from this document are recorded in [deviations.md](deviations.md).

Related documents:
- [parameters.md](parameters.md) – all parameters with default/min/max (generated)
- [features.md](features.md) – all feature switches with dependencies and profiles (generated)
- [apps.md](apps.md) – App Manager: install, update and configure apps from GitHub; package and catalog format
- [app-catalog.md](app-catalog.md) – the planned official apps (generated)
- [i18n.md](i18n.md) – translations and the language pack; coverage in [translations.md](translations.md) (generated)
- [deviations.md](deviations.md) – deviations from the original and documented assumptions
- [design/](design/) – drafts of the main console (approval before the UI is built)

---

## 0. Summary

SoundBar consists of its own kernel driver and four programs:

| Building block | File | Runs as | Task |
|---|---|---|---|
| Driver | `sbaudio.sys` | kernel (PortCls/WaveRT) | all virtual devices: VAIO inputs/outputs, cables, Hi-Fi cable – switched on/off dynamically |
| Engine | `soundbar-engine.exe` | background process in the user session | real-time mixer, device I/O, DSP, VBAN, MIDI, recorder, remote API, tray icon |
| Interface | `soundbar-ui.exe` | normal window (Win32 + WebView2) | console, settings, editors; may be closed at any time |
| Helper | `soundbar-helper.exe` | Windows service (SYSTEM) | privileged work only: install/update the driver, apply updates, registry |
| Virtual ASIO | `soundbar_asio64.dll` / `soundbar_asio32.dll` | loaded in the DAW | ASIO access to VAIO devices and the patch insert |
| App Manager | – | engine part "AppHost" + UI page "Apps" | install, update, configure and remove extra features as apps from GitHub |

Everything hangs on **one** data model: `model/parameters.toml` (every parameter with default = Voicemeeter value, range, technical limit, step, unit, restart requirement) and `model/features.toml` (every feature switch with dependencies and profiles). C++ tables, UI JSON, the English string catalog and the reference documentation are generated from it. No value is hard-wired in code.

The most important decisions (reasons in section 4):

1. **Engine in our own C++20**, no framework in the audio path.
2. **UI as a WebView2 application (TypeScript + Svelte)**, not JUCE/Qt/WinUI 3 – mainly because the same interface is also the phone remote and themes as JSON map directly to CSS variables.
3. **One WaveRT driver with dynamic endpoints** (structure after Microsoft's SysVAD sample, own code).
4. **Own lean updater instead of Velopack** – because of machine-wide installation (driver, ASIO, service), versioned folders with automatic rollback and a signed checksum file.
5. **The engine is not a session-0 service** but a background process in the user session (ASIO, plugin windows, hotkeys, gamepad and app sessions do not work in session 0).
6. **Extra features are apps** (E9, section 9, [apps.md](apps.md)): they are signed packages on GitHub and are installed, updated, configured and removed with one button in the **App Manager**. The base scope (Voicemeeter features) is built in and only switchable.
7. **English interface, other languages as an app** (E10, [i18n.md](i18n.md)): the language pack `sb.language-pack` brings 30 more languages and is updated independently.

---

## 1. Goals and guard rails

**Feature scope:** 1:1 Voicemeeter Potato 3.x + VB-Cable, VB-Cable A+B, C+D, Hi-Fi Cable & ASIO Bridge, plus the extra features from section 12 of the brief. Only behavior is rebuilt – no names, graphics, texts or code from VB-Audio. VBAN is implemented compatibly from the open specification.

**Core principle "everything adjustable":**
- Every parameter has a default (= Voicemeeter), a standard range (= Voicemeeter), a technical limit, a step, a fine step and a unit. Expert mode allows custom ranges within the technical limit.
- Counts (channels, buses, cables, streams, buttons) are data, not constants.
- Every feature has a switch (global, per channel/bus, per scene). Switched off = not in the real-time graph, no memory, not in the interface.
- Settings that need an engine or driver restart are marked in the data model (`restart = engine | driver | device`); the engine then restarts itself.

**Quality goals (measurable):**

| Goal | Measure |
|---|---|
| Stable at 128 samples | 1 h continuous run, 0 dropouts, 22 channels, 8 buses, all default modules on, reference PC (4 cores, 2018+) |
| No allocation in the real-time path | debug build with an allocation guard; Linux CI with RealtimeSanitizer for the portable core |
| Meters | 60 fps (up to 240 fps adjustable), peak hold, RMS, clip memory |
| No zipper noise | every continuous value smoothed (default 10 ms) |
| Update interruption | audio gone < 2 s, mixer state identical |
| Driver | Driver Verifier without findings, sleep/hibernate cycles without BSOD, uninstall without leftovers |

---

## 2. System overview

```mermaid
flowchart LR
  subgraph Apps["Windows apps (game, Discord, browser, DAW)"]
  end
  subgraph Kernel["Kernel: sbaudio.sys"]
    VIN["VAIO inputs\n(playback devices)"]
    VOUT["VAIO outputs\n(recording devices)"]
    CAB["Cables Cable/A/B/C/D …\n(playback → recording, own SRC)"]
    HIFI["Hi-Fi cable\n(bit-exact)"]
  end
  subgraph Engine["soundbar-engine.exe (user session)"]
    GRAPH["Real-time graph\nstrips → matrix → buses → FX"]
    IO["Device I/O\nWASAPI · KS · MME · DS · ASIO"]
    CTRL["Control\nparameters · scenes · undo · feature manager"]
    NET["VBAN · web/WebSocket · MQTT"]
    TRAY["Tray icon"]
  end
  HW["Audio hardware"]
  UI["soundbar-ui.exe\n(WebView2)"]
  PHONE["Phone browser"]
  REM["soundbar_remote.dll\nStream Deck, Touch Portal, scripts"]
  ASIO["soundbar_asio*.dll\nin the DAW"]
  HELP["soundbar-helper\n(service, SYSTEM)"]
  GH["GitHub releases\nupdates · app catalog · app packages"]
  APPS["Apps from the App Manager\naudio modules · services · UI parts · languages"]

  Apps -- playback --> VIN
  VOUT -- recording --> Apps
  Apps <--> CAB
  Apps <--> HIFI
  VIN <-- "ring buffer (shared memory)" --> GRAPH
  VOUT <-- "ring buffer" --> GRAPH
  IO <--> HW
  GRAPH <--> IO
  UI <-- "named pipe + shared memory" --> CTRL
  PHONE <-- "WebSocket (PIN/token)" --> NET
  REM <-- "named pipe" --> CTRL
  ASIO <-- "shared memory + events" --> GRAPH
  CTRL -- "driver/update jobs" --> HELP
  HELP -- "IOCTL / pnputil / SetupAPI" --> Kernel
  CTRL -- "updates, app catalog, app packages" --> GH
  APPS -- "audio modules (DLL in the graph)" --> GRAPH
  APPS -- "services (own processes)" --> CTRL
  APPS -- "UI parts and language data" --> UI
```

**Why five parts instead of one program:**
- Audio must not stop when the interface is closed, has crashed or is being updated → engine and UI are separate.
- Only a small, strictly checking part needs admin rights (helper). The engine, which loads plugins and parses network packets (VBAN), deliberately runs **without** elevated rights.
- The driver must also work without a running engine (cables are standalone like VB-Cable).

---

## 3. Processes in detail

### 3.1 Engine (`soundbar-engine.exe`)

- Started at logon through a Task Scheduler task ("at logon", adjustable delayed start, default 5 s, restart on crash). The tray entry belongs to the engine so it is there without the UI.
- **No Windows service in session 0**, because these do not work there: many ASIO drivers and their control panels, VST3 editor windows, global hotkeys and low-level keyboard events, XInput gamepads, the tray, per-user app sessions (volume mixer). In addition, a process that loads plugins and parses network data should not have SYSTEM rights.
- Exactly one engine per user session (named mutex `Local\SoundBar.Engine`).
- Crash safety: watchdog in Task Scheduler + state snapshot every 2 s (only on change) to `%LOCALAPPDATA%\SoundBar\state\autosave.json`.

### 3.2 Interface (`soundbar-ui.exe`)

- Win32 window with WebView2 (Evergreen runtime; present on Windows 11, on Windows 10 the installer installs the bootstrapper).
- The UI is a client of the engine like any other – it has no audio state of its own. Closing the UI changes nothing about the audio.
- Meter data does not come through messages but through shared memory: the engine writes a meter block, the UI host copies it into a WebView2 `SharedBuffer` per frame, the UI reads it as a `Float32Array` (no JSON, no allocation per frame).
- Other windows (Macro Buttons, Device Checker, ASIO Bridge, recorder, MIDI mapping) are windows of the same UI process.

### 3.3 Helper service (`soundbar-helper.exe`, service name `SoundBarHelper`)

- Set up once by the installer, runs as LocalSystem, start type "Manual (trigger start)" – it only starts when needed and exits after 60 s of idling.
- Named pipe with a fixed, small command set. Every command checks its inputs itself; there is no "run X" or "write file Y" command.

| Command | Check |
|---|---|
| `driver.install` / `driver.update` | package is in the installation folder, catalog signature valid, publisher = SoundBar certificate |
| `driver.restart_device` | only devices with the SoundBar hardware ID |
| `endpoint.set_format` (Device Checker) | only SoundBar endpoints, format from the allowed list |
| `update.apply` | minisign signature of the manifest, SHA-256 of every file, Authenticode of the EXE/DLLs |
| `update.rollback`, `update.confirm_healthy`, `update.launch_choice` | only versions that exist in the installation folder |
| `asio.register` / `asio.unregister` | only SoundBar DLLs from the active version folder |

### 3.4 Kernel driver (`sbaudio.sys`) and virtual ASIO driver

See section 6.

### 3.5 Launcher (`SoundBar.exe`)

Small launcher in the installation folder. Shortcuts and autostart always point to it. It asks (through the helper) which version is active, starts `app-<version>\soundbar-ui.exe` or `…\soundbar-engine.exe` and counts start attempts of a new version (the basis for automatic rollback, section 11).

---

## 4. Tech stack decisions

### E1 – Engine: C++20 without an audio framework

| | |
|---|---|
| **Decision** | Own engine in C++20 (MSVC on Windows; Clang/GCC for the portable core in the Linux CI). |
| **Reason** | The core of the product is a multi-device mixer with independent clocks, drift compensation and its own virtual devices. Common frameworks (JUCE, PortAudio, RtAudio) are designed for *one* device per stream; their I/O part would have to be replaced anyway. Real-time rules (no allocation, no locks) can only be enforced if we own the whole path. |
| **Consequence** | All backends (WASAPI, MME, DirectSound, KS, ASIO) are our own; libraries only outside the real-time path or as small, reviewed building blocks (table E8). |

The **portable core** (`core/`: data model, translations, DSP, graph, VBAN, script language, update logic) contains no Windows code and is also built and tested on Linux. That keeps tests fast and enables sanitizers that do not exist for MSVC.

### E2 – Interface: WebView2 + TypeScript + Svelte 5

Evaluated against the requirements from 0c, 10 and 12:

| Criterion | WebView2 + TS/Svelte | Qt 6 (QML) | JUCE 8 | WinUI 3 | Dear ImGui |
|---|---|---|---|---|---|
| Own console look, dense, own controls | ✔ canvas/SVG/CSS | ✔ scene graph | ✔ | ~ Fluent-style, own drawing through Win2D | ✔ |
| 60 fps meters, spectrum | ✔ GPU compositing, canvas/WebGL, SharedBuffer | ✔ | ✔ (Direct2D) | ✔ | ✔ |
| Accessibility (WCAG AA, keyboard, screen reader) | ✔ ARIA → UIA, automatic checks with axe-core | ~ custom items need manual work | ~ present, custom controls need manual work | ✔ | ✘ no screen reader |
| Right-to-left languages (Arabic, Urdu, Persian) | ✔ `dir="rtl"`, logical CSS properties | ✔ | ~ manual | ✔ | ✘ |
| Scaling 75–200 %, HiDPI | ✔ | ✔ | ✔ | ✔ | ~ |
| Themes as JSON (colors, font, density, radii) | ✔ 1:1 to CSS variables | ~ own theme system | ~ own system | ~ | ~ |
| **Phone remote (section 12)** | ✔ **the same code base** | ✘ second UI needed | ✘ second UI | ✘ second UI | ✘ |
| Testability (CI, screenshots, Linux development) | ✔ Playwright against a mock engine | ~ | ~ | ✘ Windows only | ~ |
| License | ✔ free | ~ LGPL (dynamic linking) | ✘ AGPLv3 or paid | ✔ | ✔ |
| Memory with the UI open | ✘ about 100–200 MB | ~ 60–100 MB | ✔ 30–50 MB | ~ | ✔ |

**Decision (revised 2026-12-05):** WebView2 + plain JavaScript ES modules, no framework and no build step (`ui/`). The original plan named Svelte 5 + Vite; without a dependency chain there is nothing to download or update, the attack surface is smaller, and WebView2 and every phone browser load the modules directly. The architecture is unchanged: the UI is a pure client of the control protocol. `tools/ui-dev/mock-engine.mjs` serves the UI with a simulated engine for development; `node --test ui/tests/*.test.mjs` checks the logic.

Original evaluation: Meters, EQ curves, spectrum and the cable view as canvas/WebGL outside framework rendering. Own controls, no UI component library. Fonts: IBM Plex Sans + IBM Plex Mono (OFL, bundled, no online dependency); for scripts Plex does not cover (e.g. Devanagari, Bengali, Tamil, Thai, Arabic), the matching Noto fonts are bundled with the language pack. Icons: Lucide (ISC).

**Reason:** The strongest argument is the phone remote on Wi-Fi: it is the same UI with a different layout, served by the engine's HTTP server. Second, JSON themes map directly to CSS variables. Third, the UI is a pure client of the documented control protocol (section 7) – it stays replaceable if WebView2 turns out to be the wrong choice.

**Countermeasures for the weaknesses:** memory – the UI may be closed, the engine stays lean (target < 60 MB). Start time – the UI process optionally stays warm in the tray for 5 min after closing. "Web look" – the design rules from 0c are hard requirements, the drafts in `docs/design/` are approved before building.

### E3 – Driver: one WaveRT adapter with dynamic endpoints

| | |
|---|---|
| **Decision** | One root-enumerated device "SoundBar Virtual Audio" (`ROOT\SOUNDBARAUDIO`), a PortCls adapter driver with WaveRT miniports. Endpoints (VAIO, cables, Hi-Fi) are registered and removed at runtime (pattern like SysVAD for dynamic endpoints). Control through IOCTL. |
| **Reason** | WaveRT is the model Windows 10/11 expects for low latency (IAudioClient3, packet mode). One adapter instead of many device nodes: switch cables on and off without device installation, one driver version, one update path. |
| **Alternatives** | One device node per cable (SwDevice) – simpler per device, but every count change is a PnP installation with admin rights. AVStream instead of PortCls – more freedom, but much more own code for the same result. |

### E4 – Updater: own lean updater instead of Velopack

| Requirement from 0d | Velopack | Own updater |
|---|---|---|
| Version folders `app-x.y.z\`, the old version stays until the new one started successfully | ✘ one `current` folder | ✔ |
| Automatic rollback after a failed start | ✘ not built in | ✔ start counter in the helper |
| Signed checksum file (own key) in addition to Authenticode | ~ only hashes in the feed | ✔ minisign (Ed25519) |
| Delta = only changed files, from *any* previous version | ~ binary deltas between package sequences | ✔ file manifest |
| Machine-wide parts (driver, ASIO DLL for all DAWs, service) | ✘ designed for per-user installation | ✔ through the helper service |
| Engine as a permanent process + ASIO DLL in foreign processes | ~ coordination is ours anyway | ✔ |
| Effort | low | medium (estimated 2,000 lines of C++ + release scripts) |

**Decision:** own updater. Cryptography and downloads use reviewed building blocks (Monocypher for Ed25519/BLAKE2b, WinVerifyTrust for Authenticode, WinHTTP for HTTPS). Details in section 11.

### E5 – First installation: Inno Setup 6, logic in the helper

The installer copies files, sets up the helper service and then calls `soundbar-helper.exe --setup`. Driver installation, device creation, ASIO registration, the autostart task and uninstallation live in the helper (C++, testable, also usable by updates). Inno Setup is available on the GitHub Windows runners and free for commercial use. The installer itself is English; with the language pack installed later the program switches language, the installer does not need to.

### E6 – Communication

| Path | Transport | Content |
|---|---|---|
| UI ↔ engine | named pipe `\\.\pipe\SoundBar.<SID>.control` (ACL: only the user, `PIPE_REJECT_REMOTE_CLIENTS`) | JSON messages (section 7.2) |
| Engine → UI (meters, spectrum) | shared memory `Local\SoundBar.Meters` | binary block, seqlock |
| Remote DLL ↔ engine | the same named pipe | the same messages |
| Phone/browser ↔ engine | HTTP + WebSocket (off by default; only 127.0.0.1, or LAN after approval) | the same messages, PIN pairing, token |
| DAW (ASIO) ↔ engine | shared memory + event pairs | audio blocks |
| Engine ↔ driver | IOCTL + mapped ring buffer + "clock page" | audio, clock, control |
| Engine ↔ helper | named pipe `\\.\pipe\SoundBar.Helper` | fixed commands (3.3) |

### E7 – Build and tools

- CMake ≥ 3.24 for everything except the driver; the driver through MSBuild with the WDK (in CI as the NuGet package `Microsoft.Windows.WDK.x64`).
- UI: plain ES modules and CSS (no build step); Node 22 only for the tests and the mock engine.
- Generators: Python ≥ 3.11 (standard library only: `tomllib`).
- CI/release: GitHub Actions (Windows and Linux runners), changelog with git-cliff from Conventional Commits.
- Versioning: SemVer. App version from the git tag, the driver with its own version (`version.json`).

### E8 – Third-party libraries

Permissive licenses only; none of them in the real-time path except where noted.

| Building block | Library | License | Where |
|---|---|---|---|
| JSON (control, profiles, translations) | nlohmann/json | MIT | control path |
| Signature verification | Monocypher (Ed25519, BLAKE2b) | BSD-2 / CC0 | updater |
| Tests | doctest | MIT | tests |
| FFT (spectrum, HRTF convolution) | PFFFT | BSD-like | analysis/engine worker; convolution in the RT path pre-allocated |
| File reading (player) | dr_wav / dr_flac / dr_mp3 | public domain / MIT-0 | worker |
| Writing FLAC | libFLAC | BSD-3 | recorder thread |
| Writing MP3 | LAME (as a DLL) | LGPL | recorder thread |
| AI noise filter | RNNoise (default), DeepFilterNet through ONNX Runtime (optional) | BSD-3 / MIT, Apache-2 | strip module (own worker thread with fixed latency) |
| HRTF files | libmysofa | BSD-3 | loading outside RT |
| Update packages | zstd | BSD | updater |
| Reading app packages (.sbapp = ZIP) | miniz | MIT | AppHost (not real-time) |
| HTTP/WebSocket server | civetweb | MIT | remote control |
| VST3 hosting | Steinberg VST3 SDK | MIT (from 3.8) | plugin host (check the license again when integrating) |
| ASIO | Steinberg ASIO SDK | Steinberg license or GPLv3 | headers only, **not in the repo**; CI downloads it from secret-protected storage |
| WebView2 | Microsoft.Web.WebView2 SDK | Microsoft license (loader redistributable) | UI |

Resampler, biquads, compressor, gate, reverb, delay, bus modes, VBAN, script language, SHA-256, SemVer and plural rules are our own code (full control over real-time behavior, testable against reference values).

### E9 – Extra features as apps (App Manager)

| | |
|---|---|
| **Decision** | The feature manager becomes the **App Manager**. The base scope stays built in: Voicemeeter features, driver, channels and groups, updates, device recognition, undo, diagnostics. Extra features – everything from section 12 of the brief and standalone tools such as Macro Buttons, Device Checker and ASIO Bridge – are **apps**: signed packages on GitHub, loaded with "Install" in the App Manager, configured, updated and removed there. |
| **Reason** | Client request. Plus: a smaller base installation, own versions and updates per extra feature without a new SoundBar version, and features that are not installed provably cost nothing. |
| **Structure** | An app consists of one or more parts: audio module (DLL with a stable C interface, runs in the real-time graph), service (own process, speaks the control protocol), UI part (web bundle for settings and views), language data, parameter and switch definitions in the data model format, assets (AI models, HRTF files). |
| **Consequence** | From phase 2 on there is a stable module interface (ABI version) and a versioned control protocol. The catalog and packages are signed with minisign like SoundBar updates. Details: [apps.md](apps.md). |

### E10 – Languages: English base, language pack as an app

| | |
|---|---|
| **Decision** | All texts in code, data model and interface are English. Translations are key-based JSON catalogs; the English catalog `i18n/en.json` is generated from the data model and `i18n/ui.toml` and installed with SoundBar. All other languages come from the app `sb.language-pack` (30 languages: the most spoken ones worldwide plus the major European languages). |
| **Reason** | Client request. Translations can be corrected and extended without a SoundBar release; users who only need English download nothing. |
| **Consequence** | The generator validates every translation (keys, placeholders, plural forms per CLDR rule family). The C++ core (`sb::Translations`) loads the catalogs, picks the language with a fallback chain and the plural form. The UI supports right-to-left layouts. Details: [i18n.md](i18n.md). |

---

## 5. Audio engine

### 5.1 Threads and real-time rules

| Thread | Priority | Task |
|---|---|---|
| Mix thread | MMCSS "Pro Audio", `AVRT_PRIORITY_CRITICAL` | one cycle = fetch inputs → compute the graph → write outputs |
| Device threads (per device with its own clock) | MMCSS "Pro Audio" | WASAPI events, MME/DS buffers, KS notifications; fill/drain ring buffers |
| ASIO callback | from the ASIO driver | with ASIO as master: is the mix cycle at the same time |
| Control thread | normal | pipe, parameters, scenes, undo, feature manager, graph rebuild |
| Worker pool | below normal | recorder writing, spectrum/FFT, meter preparation, file decoding, AI noise filter |
| Network | above normal | VBAN send/receive (own jitter buffer) |

Rules for everything that runs in the mix or device threads:
- no allocation, no `new`/`delete`, no locks, no I/O, no system calls except the audio APIs themselves;
- communication only through lock-free SPSC queues (control → RT), seqlock/triple buffers (RT → control) and atomic pointer swaps (graph);
- FTZ/DAZ set (denormals); SSE2 as the baseline, AVX2 chosen at runtime;
- debug builds replace `operator new` in the RT thread with a guard that aborts immediately.

### 5.2 Clock, master, drift compensation, resampling

- **Master clock:** by default the device on A1 (like Voicemeeter). The main sample rate comes from A1 or is forced (`engine.sr_source`, `engine.sr_preferred`).
- **All other devices** have a ring buffer and an **adaptive resampler**: nominal ratio (e.g. 44,100 → 48,000) × drift factor. A PI controller sets the drift factor from the ring buffer fill level (target: half the buffer, correction typically < ±200 ppm). Quality per device: fast (cubic), good (polyphase 32 taps), very good (polyphase 64 taps), off (only with the same rate and the same clock – otherwise a warning).
- **Bit-exact paths:** VAIO devices are driven by the engine clock (5.6, 6.2), so they need no resampler. The option "follow sample rate" (extra feature) switches an output device to the source's rate instead of resampling and shows the real chain source → engine → device.
- **Swift mode:** the engine computes in sub-blocks (½ or ¼ of the A1 buffer) with its own high-resolution timer (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`). Virtual devices and inputs with small buffers are served more often – lower latency on virtual paths, higher CPU load. *Assumption:* Voicemeeter's exact method is not published; the visible behavior is rebuilt (see deviations.md).
- **A device disappears:** the ring buffer is filled with silence, the device is marked as "missing", a fallback device (if set) takes over. If the master disappears, an internal timer clock takes over until A1 is back; with `engine.auto_restart` the engine restarts itself afterwards.

### 5.3 Signal graph

The mixer is a directed acyclic graph of nodes: sources (device input, VAIO ring, app capture, loopback, VBAN input, player, bus return, sources from app modules such as the soundboard), strips, buses, effect buses (reverb, delay/multiband, FX1/FX2), sinks (device output, VAIO ring, VBAN output, recorder, direct out, ASIO client).

- The control thread translates the model into a flat **render program** (topologically sorted list of operations with pre-reserved buffers).
- The mix thread runs the program. Structural changes (add/delete a channel, module on/off, routing) create a new program that is taken over at the start of a cycle by an atomic pointer swap. The old one is freed in the worker as soon as the mix thread provably no longer uses it (epoch counter). → **Add channels while running, without an engine restart.**
- When a module is switched on or off, the old and new states run in parallel during the crossfade time (default 10 ms) and are crossfaded; afterwards the switched-off module disappears from the program entirely (no CPU, no memory).
- **Feedback protection:** bus returns are checked for cycles before the swap. A cycle is rejected and explained in the UI ("Bus B2 feeds channel 9, which goes to B2"). Optional for experts: a cycle with exactly one block of delay.
- **CPU per channel:** every node measures its compute time (TSC, averaged), shown per channel.

### 5.4 Signal flow

**Input channel (strip), default order:**

```
input → trim/phase → [insert pre] → gate → compressor → denoiser → AI noise filter
→ de-esser/expander/exciter/saturation (extra) → Intellipan (color | position/3D | modulation)
→ voice modeler → 3-band EQ (virtual) → karaoke (virtual) → 6-band EQ → [insert post]
→ pre-fader taps (recorder, direct out "pre", FX sends "pre")
→ fader/mute/solo → limiter (yellow | green 5 ms lookahead) → ducking → loudness normalization
→ post-fader taps → matrix: own level per bus (gain layer), pre/post selectable → buses
```

M.C (center mute), mono and the 5.1 panner sit at the matrix input. The order of the dynamics/tone modules can be changed in expert mode.

**Bus (output):**

```
sum (32 bit, optionally 64 bit) + FX returns → bus mode matrix (14 modes) → master EQ (6 cells per channel,
trim, delay) → gain/mute → limiter → peak remover → crossfeed/HRTF/AutoEQ (extra) → mono/swap
→ output delay → output device (resampler if needed) / VAIO ring / VBAN / recorder
```

**Effects:** reverb and delay (or the multiband compressor instead of delay) are their own buses with a send from every strip (0 … 10, pre/post) and a return into every bus (0 … 10). FX1/FX2 send through any device channels (ASIO, WASAPI, KS) to external devices and bring the result back.

### 5.5 Parameters in the real-time path

- Continuous parameters (level, pan, sends, EQ) are smoothed in the module: levels with a per-sample ramp, filters with coefficient interpolation per sub-block (32 samples), abrupt type changes with a crossfade.
- Discrete parameters (mute, routing, mode) with a short crossfade (default 10 ms) so nothing clicks.
- Every parameter carries its smoothing time (`smooth`) in the data model; default 10 ms.

### 5.6 Device backends

| API | Mode | Clock | Notes |
|---|---|---|---|
| WASAPI shared | event-driven, `IAudioClient3` for small periods where the driver allows it | device | Windows mixer in between; format conversion is ours |
| WASAPI exclusive | event-driven, period-aligned | device | format negotiation 32f/32/24/16, channel masks |
| MME | `waveIn`/`waveOut`, n buffers | device (coarse) | compatibility; default buffer 1024 |
| DirectSound | notification positions | device (coarse) | addition compared with the original |
| Kernel Streaming | directly through `KsCreatePin`; WaveRT pins (position register, notification) and classic pins | device | lowest latency without ASIO; device-specific, so after WASAPI/ASIO |
| ASIO | Steinberg host interface | ASIO driver | one ASIO driver per process (ASIO limit); SR mode "driver"/"force" |
| VAIO (ours) | ring buffer in shared memory | **engine** | the engine writes its clock into a clock page; the driver derives the position from it → no drift, no resampler |
| App channel | process loopback (`AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK`) | Windows engine | per the docs from build 20348 (Windows 11); on Windows 10 fallback to app routing |
| Loopback channel | WASAPI loopback on any playback device | device | |

Overridable per device: sample rate, buffer, channel count, channel selection, resampler quality, fallback device.

**App routing in the mixer (extra):** the assignment "app → channel" sets the default device per app. Windows offers no documented interface for this; the version-dependent, undocumented audio policy interface that well-known tools also use is used. Therefore: behind its own switch, with version detection, and a fallback to process loopback + muting the app session on the original device.

### 5.7 Recognizing devices

A fingerprint is stored: API, endpoint ID, name, adapter name, instance ID (for USB incl. VID/PID, serial number, container ID). At startup and on every device event it is scored (exact ID > same hardware on another port > same name). Matches above the threshold are connected silently, uncertain matches are offered for confirmation in the status bar.

### 5.8 Meters and analysis

- The engine measures per channel the peak (since the last read), RMS (300 ms), clip (stays until reset), optionally true peak (4× oversampled) and LUFS (EBU R128: momentary, short-term, integrated).
- Peak hold, decay and scale are computed by the UI (purely visual, adjustable).
- Spectrum/spectrogram/correlation: tap in the RT thread into a ring, FFT in the worker, only for channels whose view is open.

### 5.9 Diagnostics

Every dropout creates an entry with a timestamp (QPC + wall clock), device, cause (ring empty, ring full, cycle too late, drift controller at its limit, device lost, driver DMA error) and context (buffer, CPU of the cycle). High DPC latency is detected indirectly (wake-up delay of the mix thread); a real DPC measurement through ETW is optional with admin rights through the helper. Export as JSON Lines and CSV.

### 5.10 Performance budget (guideline, 48 kHz, 128 samples = 2.67 ms)

Target: cycle ≤ 35 % of the budget with the default layout and all default modules → about 0.9 ms. Biquads vectorized as SoA across channels, summing vectorized, reverb/delay once per effect bus instead of per channel.

---

## 6. Virtual devices

### 6.1 Structure of `sbaudio.sys`

- One root-enumerated device, INF class `MEDIA`, PortCls adapter driver, WaveRT miniports, own topology miniports.
- **Endpoint types:**
  - **VAIO input:** playback device for apps → ring → engine (strip).
  - **VAIO output:** engine (bus) → ring → recording device for apps.
  - **Cable:** playback pins "Speaker" (up to 8 channels) and "Line" (up to 16 channels) → kernel ring with SRC → recording pin. Runs without the engine.
  - **Hi-Fi cable:** like a cable but without SRC; input and output must have the same rate, otherwise the second stream is rejected and the control window reports the mismatch.
- The configuration lives in the device's software key (`Endpoints\NN`: type, name, icon, channels, formats, max latency, volume behavior, loopback). At startup all active endpoints are registered; at runtime an IOCTL adds or removes endpoints. Switched-off endpoints disappear from the Windows device list.
- Endpoint IDs stay stable as long as the reference name and pin stay the same – Windows app assignments survive off/on and driver updates.

### 6.2 Data path

- One cyclic WaveRT buffer per stream (packet mode for `IAudioClient3`), position and notification from a high-resolution kernel timer (`ExAllocateTimer` with `EX_TIMER_HIGH_RESOLUTION`, 1 ms).
- In the timer DPC data is copied between the WaveRT buffer and the endpoint ring (a few kB per ms).
- **Endpoint ring ↔ engine:** non-paged memory, mapped into the engine process through an MDL (during the IOCTL in the engine's context; unmapped in `IRP_MJ_CLEANUP` of the engine handle). Header with 64-bit write/read counters, format, sequence.
- **Clock page:** the engine writes its sample counter and QPC timestamp every cycle; the driver computes the position of the VAIO endpoints from it → VAIO runs exactly on the engine clock. Without the engine (or if the clock page is stale) the endpoint keeps running on its own timer and delivers silence or discards data so no app hangs.
- **Control path:** own control device object next to PortCls (dispatch forwarding) with a device interface; alternative: own KS property set on the filter. Decided after a prototype in phase 3.
- Floating point in the kernel only SSE2 (x64); AVX only inside `KeSaveExtendedProcessorState`. The cable SRC is a polyphase filter with fixed-point coefficients (bit-stable, no FPU state questions).

### 6.3 Cables: sample rate and max latency

- Internal rate (default 48 kHz, list 44.1 … 192 kHz + free value); input and output may have other rates → SRC in the kernel with quality fast / good / very good / off (bit-exact, then only with the same rate).
- Max latency = size of the internal ring in samples (default 7168), scaled with internal rate ÷ I/O rate. Rule: max latency ≥ 3 × the largest client buffer. If violated: red warning with a suggested value.
- Statistics per cable: distribution of client buffer sizes (b128 … b2048, for the Hi-Fi cable up to 2048), DMA error counter (ring over-/underrun), current formats.

### 6.4 IOCTL set (draft)

| Code | Purpose |
|---|---|
| `GET_VERSION` | driver version, protocol version (matched with the app, section 11.4) |
| `LIST_ENDPOINTS` / `ADD_ENDPOINT` / `REMOVE_ENDPOINT` / `CONFIGURE_ENDPOINT` | manage endpoints |
| `MAP_RING` / `UNMAP_RING` | map a ring into the engine |
| `MAP_CLOCK_PAGE` | map the clock page |
| `GET_STATS` / `RESET_STATS` | buffer statistics, DMA errors, levels (for the cables' control windows) |
| `SET_CABLE_PARAMS` | internal rate, max latency, SRC quality, volume behavior |

### 6.5 Names, icons, formats, volume, loopback

- Names and icons come from the endpoint configuration key; "Reset pin name/icon" restores the default and re-registers the endpoint. Device names shown in Windows stay English (they are identifiers that apps store).
- Formats: 16/24-bit PCM and 32-bit float, channels and rates per configuration. The Device Checker can set an endpoint's Windows default format (through the helper, admin rights).
- **Windows volume control off (default):** the endpoint reports a volume node but does not apply it → the signal stays bit-exact. **On:** the driver applies the volume.
- **Loopback (on by default):** *assumption* – see deviations.md. Implemented: if the engine is not running, the driver connects the VAIO input and VAIO output of the same pair directly (like a cable) so apps keep running and audio passes.

### 6.6 Signing and installation

- **Development:** test signing (`bcdedit /set testsigning on`, Secure Boot off), test certificate in the "Trusted Publishers" store.
- **Release:** EV code signing certificate (for the Partner Center account) + **attestation signing** through the Microsoft Hardware Dev Center. With that the driver loads on Windows 10/11 desktop with Secure Boot. CI creates the CAB; submission is manual at first, later through the Partner Center API.
- **Installation (helper):** driver package into the driver store (`DiInstallDriver`), create the root device (SetupAPI: `SetupDiCreateDeviceInfo` + `DIF_REGISTERDEVICE`), bind the driver (`UpdateDriverForPlugAndPlayDevices`).
- **Update without reinstallation:** new package through `pnputil /add-driver … /install` or `UpdateDriverForPlugAndPlayDevices` on the same device node → device ID, endpoint IDs and app assignments stay. Reboot only if Windows reports it (`RebootRequired`); until then the old driver keeps running.
- Microsoft discontinued DIFx; it is not used.
- **Uninstallation:** remove the device, delete the package from the driver store (`pnputil /delete-driver … /uninstall`), check the configuration key and MMDevice leftovers.

### 6.7 Driver tests

Driver Verifier (standard rules + DDI compliance), CodeQL driver rules, InfVerif, ApiValidator; HLK subset (DevFund: PnP, sleep/hibernate with pwrtest, surprise removal); own stress test: 1,000 × endpoint on/off, 24 h cable run with changing rates, measuring drift and DMA errors; uninstall without leftovers (registry and driver store compared before/after).

### 6.8 Virtual ASIO driver

- COM in-proc server with the IASIO interface, 64 and 32 bit. Registered under `HKLM\SOFTWARE\ASIO` (through the helper).
- Instances: one ASIO entry per VAIO device (default up to 4 simultaneous clients, adjustable), plus "SoundBar Insert" for the patch insert.
- The clock comes from the engine: the engine signals an event per block, a thread in the DAW calls `bufferSwitch`. If the DAW does not answer → the engine bypasses and counts the error.
- The DLL lives in the version folder; on updates the registration is switched to the new folder. Running DAWs keep the old DLL – so the shared memory protocol is versioned and the engine speaks at least the previous version.

### 6.9 ASIO Bridge and Device Checker

- **ASIO Bridge** is an app with its own process (preinstalled with SoundBar): Hi-Fi cable → ASIO device. Its own process because a process can practically load only one ASIO driver at a time and the engine needs its own for A1. The bridge maps the cable ring directly. "Pass Through" (default): intermediate buffer, robust. "ASIO Direct": the ASIO callback reads directly from the cable ring, lowest latency, needs the same rate. The rate of the cable input is transferred to the ASIO device automatically. Warnings as in the brief (rate mismatch blinking, ASIO buffer > ⅓ max latency, wrong ASIO clock with the measured rate in red, "STOPPED" with a restart button).
- **Device Checker** (app, preinstalled with SoundBar) lists all SoundBar endpoints with driver state and format (rate, bits, channels) and allows changing the format through the helper.

---

## 7. Control and protocols

### 7.1 Addressing and script language

Every parameter has a canonical path: `strip[0].gain`, `bus[2].eq.ch[1].cell[3].freq`, `vban.out[0].port`. Voicemeeter-compatible names also work (from the data model, field `vm`), case-insensitive, index in `[]` or `()`:

```
Strip(0).Gain = -6;          Strip[0].Gain = -6;          strip[0].gain = -6
Bus(2).Mute = 1;             Strip[1].A1 = 1;             Bus[0].EQ.channel[1].cell[3].f = 1000
Strip[0].Gain += 3;          Strip[0].Gain -= 1.5;
Strip[0].FadeTo = (-20, 2000);    Strip[0].FadeBy = (6, 500);     Wait(250);
Command.Restart = 1;  Command.Load = "C:\…\Profile.json";  Command.Save = …;  Command.Reset = 1;
Command.Lock = 1;  Command.Show = 1;  Command.Shutdown = 1;
Feature("net.vban") = 0;     Scene("Gaming").Recall = 1;
Soundboard.Pad(3).Play = 1;  Soundboard.StopAll = 1;       (commands of installed apps)
```

The same parser serves the remote DLL, VBAN text, macro buttons, MIDI actions, hotkeys and the command line. Fade times 0 … 120,000 ms. Script keywords are English and are not translated.

### 7.2 Control protocol (named pipe / WebSocket)

Messages are JSON objects with a length prefix (pipe) or text frames (WebSocket):

```jsonc
{"op":"hello","client":"ui","protocol":1}
{"op":"set","path":"strip[0].gain","value":-6.0,"gesture":"g42"}   // gesture = undo group
{"op":"script","text":"Strip(0).Gain = -6; Bus(2).Mute = 1;"}
{"op":"get","paths":["strip[*].gain"]}
{"op":"subscribe","paths":["strip[*]","bus[*].mute"],"maxRateHz":60}
{"op":"struct","action":"add_strip","template":"mic","type":"hardware"}
{"ev":"changed","path":"strip[0].gain","value":-6.0,"source":"midi"}
{"ev":"dropout","device":"A1","cause":"ring_empty","t":"2026-12-05T20:14:03.112Z"}
```

Answers carry the request ID. Changes are collected and sent at most at the subscribed rate. Messages carry keys and values, never translated texts; every client translates for itself.

### 7.3 Remote DLL and audio callback API

- `soundbar_remote64.dll` / `…32.dll` with a C ABI: log in/out, read/set values (number/text), run a script, "changed?" query and change callback, read levels, version.
- **Audio callback** at three points (inputs after trim, bus input before bus DSP, bus output before the device): shared memory + an event pair per client; the engine waits at most an adjustable fraction of the cycle, otherwise it passes through and counts the error.
- Deliberately **no** rebuild of the Voicemeeter remote DLL under its name (brief: no VB-Audio names). Stream Deck and Touch Portal get their own plugins over WebSocket (phase 6).

### 7.4 Web remote and MQTT

- The engine's HTTP server serves the UI in the phone layout; WebSocket at `/ws`. The phone UI uses the same language as the desktop unless the browser asks for another one that is installed.
- Default: off. When switched on, only `127.0.0.1` at first; LAN must be enabled explicitly.
- Pairing: 6-digit PIN in the desktop UI → token for the device (revocable), limited PIN attempts, check of the `Origin` header (protects against foreign web pages that talk to `ws://127.0.0.1`), optional TLS with a self-signed certificate.
- MQTT: state and commands under `soundbar/<computer>/…`, Home Assistant discovery optional.

### 7.5 VBAN

Compatible with the open VBAN specification:
- 28-byte header: `'VBAN'`, `format_SR` (5-bit rate index + 3-bit sub-protocol), `format_nbs` (samples − 1, max. 256), `format_nbc` (channels − 1), `format_bit` (data type + codec), stream name (16 bytes), frame counter (32 bits). Payload ≤ 1,436 bytes.
- Rates only from the VBAN table (21 values from 6,000 to 705,600 Hz) – an arbitrary free value cannot be expressed in the protocol (see deviations.md).
- Sub-protocols: audio, serial (incl. MIDI), text (remote commands → script parser, only from approved IP addresses and stream names), video *(check the format against the specification in phase 5)*.
- Input: jitter buffer (network quality 0 … 4 sets the depth) + adaptive resampler against network drift. The format is read and shown.

### 7.6 MIDI, macro buttons, input devices

- MIDI through WinMM (available everywhere), optionally Windows MIDI Services. Learn mode, PTT, feedback single/double with freely chosen values (default 127/0), map as JSON (import of the Voicemeeter MIDI map as XML planned).
- Macro buttons: own UI window, trigger logic in the engine (keyboard hotkeys, mouse, XInput up to 4, MIDI, HID, audio trigger with threshold + hold time). Actions: scripts, sending key presses, launching programs, MIDI to 2 devices, VBAN text/MIDI, DMX512 over serial (Enttec Pro protocol or Open DMX).
- Windows volume keys can be tied to a selectable bus.

### 7.7 Security (overview)

| Attack surface | Measure |
|---|---|
| A foreign web page talks to `ws://127.0.0.1` | token required, origin check, off by default |
| LAN remote control | PIN pairing, token per device, attempt limit, optional TLS |
| VBAN text as remote control | off by default, IP list, stream name |
| Helper service (SYSTEM) | fixed command set, signature checks, no free paths/commands, pipe ACL |
| Update packages | minisign signature (own key) + SHA-256 + Authenticode publisher |
| Translation files | data only (JSON); placeholders are filled as plain text, never as markup or script |
| Driver IOCTLs | lengths/indices checked, fuzzing in phase 3, Driver Verifier |
| Plugins (VST3) | in the engine process; a sandbox process as a later option |

---

## 8. Data model (overview)

Full table in [parameters.md](parameters.md).

- **Source of truth:** `model/parameters.toml`, `model/features.toml` and `model/apps.toml`; interface strings in `i18n/ui.toml`.
- **Generator** `model/generate.py` validates (default within the range, range within the limit, step > 0, enum default present, feature IDs exist, no dependency cycles, translations consistent) and generates:
  - C++ tables for the engine and tools,
  - `params.json` / `features.json` for the UI (the expert view is built from them automatically),
  - the English string catalog `i18n/en.json`,
  - the reference documents.
- **Profile** = JSON with a format version; contains feature switches, layout (channels/buses with stable IDs), parameter values, groups, scenes, range overrides of expert mode, MIDI maps, macro layouts, device fingerprints. Profiles store keys and values, not translated texts, so they work in every language.

## 9. App Manager and feature switches

The App Manager is the one place where all features are managed. Full specification: [apps.md](apps.md), list of apps: [app-catalog.md](app-catalog.md).

- **Built in:** base scope (Voicemeeter features, driver, channels and groups, updates, device recognition, undo, diagnostics). Only switches here, no installation.
- **Apps:** extra features as their own packages on GitHub. States: available → downloading → installed (on/off) → update available. Buttons: install, update, on/off, settings, remove. Dependencies between apps are installed along after asking.
- **Preinstalled:** the four tool apps of the Voicemeeter scope (Macro Buttons, Device Checker, ASIO Bridge, Voicemeeter Import) ship with the installer. The Potato scope is therefore complete without internet; updates still come through the App Manager.
- **Settings** of every app are generated by the App Manager from its parameter definitions (same format as `model/parameters.toml`). An app can also bring its own settings page.
- **Feature switches** apply equally to built-in features and the features of installed apps: ID (e.g. `strip.gate`, `net.vban_midi`), group, origin (`vm`, `core`, `extra`), levels (global / channel / bus / scene), restart requirement, dependencies, profile membership.
- Effective state = installed **and** globally on **and** scene (if set) **and** channel/bus (if set).
- Switching on pulls in dependencies (for apps: installation after asking); switching off asks whether dependent features should go off too.
- Settings of switched-off or removed apps stay in the profile; removing asks whether they should be deleted.
- Profiles: **Minimal** (no apps), **Voicemeeter Potato scope** (default; only the preinstalled tool apps), **Streamer** (installs the matching apps with one click), **Everything on**.
- All switches and app states are parameters (`feature.<id>`, `app.<id>.enabled`) and therefore controllable through the API, MIDI, macros, hotkeys and scenes. Installing and removing only work from the local interface, not through remote control.

## 10. Interface (structure, not design)

- **Console design** chosen on the welcome screen at the first start (water button) and changeable in the settings (`ui.console_design`): A channel strips (default), B matrix, C focus/streamer – all three are built on the same components ([design/](design/)).
- Views: **Console** (hardware on the left, virtual in the middle, buses on the right – freely reorderable), **Simple**, **Expert** (every parameter, generated from the data model), **Compact/Streamer**, **Matrix**, **Cable view** (connect nodes). Matrix and cable view show the same model.
- Control rules for all controls: double-click = default, right-click = exact input, mouse wheel = step, Shift + mouse wheel = fine step, tooltip with range and unit, keyboard: arrows/Page/Home/End.
- Undo/redo through gesture groups (one fader move = one step), A/B comparison per module.
- **Languages:** English texts, translations from the language pack by key (`sb::Translations`, [i18n.md](i18n.md)); language selection in the settings (`app.language`, default: Windows display language). Numbers always in monospace with tabular figures and the locale's decimal separator; units (dB, Hz, ms) stay unchanged. Right-to-left languages mirror the layout, faders and meters keep their direction.
- Accessibility: all controls with an ARIA role (`slider`, `switch`, `button`), `aria-valuetext` ("−6.0 dB"), visible focus, high-contrast theme, automatic checks (axe-core) in CI; the document language (`lang`) follows the selected language for screen readers.

## 11. Updates and release pipeline

### 11.1 Release content (per GitHub release)

| Asset | Content |
|---|---|
| `release-manifest.json` | product, version, channel, platform, minimum updater version, driver version, every file with path, size and SHA-256, packages (full and delta) |
| `release-manifest.json.minisig` | minisign signature (Ed25519 over BLAKE2b-512); trusted comment `soundbar-release version=<v> file=release-manifest.json` |
| `SoundBar-<v>-win-x64.zip` | full package (packed reproducibly) |
| `SoundBar-<old>-to-<v>-win-x64.zip` | delta to the previous version: only changed and new files, removed ones are listed in the manifest |
| `SHA256SUMS` + `SHA256SUMS.minisig` | checksums of all release files |
| `SoundBar-Setup-<v>.exe` | first installation (from phase 7) |
| `sbaudio-<driver version>.cab` | driver package (attestation signed), only when the driver version changes (from phase 3) |

Created by `tools/release/make_release.py`, read and planned by `core/include/sb/update.hpp` (`ReleaseManifest`, `plan_update`, `pick_update`). A delta applies to exactly one previous version; if it does not match the installed version (e.g. a file was modified), the updater downloads the full package.

The updater ignores releases without a manifest.

App packages and the app catalog live in the same repository as their own releases (`app-<id>-v<version>` and the continuously replaced release `catalog`). They have no SoundBar manifest and therefore do not disturb the updater. Details: [apps.md](apps.md).

### 11.2 Client flow

1. **Check** at startup and every `update.interval_h` hours (default 6): `GET /repos/{owner}/{repo}/releases?per_page=20` with `If-None-Match` (ETag; 304 answers do not count against the rate limit), a generic user agent, no token. Repo, channel, proxy, time window, "Wi-Fi only" and skipped versions come from the settings.
2. **Choose:** the highest SemVer version in the selected channel (stable = no pre-release; beta = pre-release with `-beta`/`-rc`; nightly = all pre-releases), greater than the running one, not skipped, not marked as broken, with a manifest.
3. **Show:** an unobtrusive note in the status bar, changelog = release text as Markdown.
4. **Download** in the background to `%LOCALAPPDATA%\SoundBar\updates\<v>\`: manifest + signature → verify → compare with the manifest of the installed version → delta package if it matches the installed version exactly, otherwise the full package.
5. **Verify:** minisign signature with the built-in public key, SHA-256 of every file, Authenticode of every EXE/DLL (publisher per manifest). Errors → discard everything, note in the log.
6. **Apply:** the helper verifies *again* (it is the trust boundary), builds `Program Files\SoundBar\app-<v>\` (unchanged files are copied from the running version), marks `<v>` as "pending".
7. **Switch:** immediately or at the next exit (setting). The engine writes its state to `state/handover.json` and exits, the launcher starts the new engine, which restores the state exactly. Target < 2 s audio pause.
8. **Confirm:** after 30 s of error-free running (engine cycles running, UI connected) the new version reports "healthy" → it becomes current, the previous version stays as a fallback, older ones are deleted.

### 11.3 Automatic rollback

The helper keeps `C:\ProgramData\SoundBar\install-state.json` (current, previous, pending, start attempts, broken versions). If the pending version fails to reach "healthy" twice, it is marked as broken and the previous one is started again. "Restore previous version" in the UI does the same by hand. The logic is implemented platform-independently in `core/` and tested.

### 11.4 Driver updates

- The driver has its own version (`version.json` → `driver`). Only when it rises in the manifest is the driver package downloaded and applied through the helper (6.6). Otherwise the driver is left untouched.
- App and driver exchange their protocol version at startup (`GET_VERSION`). If it does not match, the UI shows a clear message and offers the driver update; the engine keeps working without virtual devices instead of crashing.

### 11.5 GitHub Actions

- `ci.yml` (every push/PR): Linux – generator checks including translations (docs up to date?), build and test the core, minisign compatibility test with the real `minisign`; Windows – build and test the core, engine and tools with MSVC; later UI (lint, tests, Playwright) and driver (WDK, InfVerif).
- `release.yml` (tag `v<SemVer>`, must match `version.json`): build and install on Windows, Authenticode sign (if the secrets exist), then `make_release.py` (full package, delta to the previous version, manifest, `SHA256SUMS`), sign with minisign and verify against `keys/soundbar-release.pub`, changelog with git-cliff (`cliff.toml`), create the release (pre-release if the version contains a `-`). Started manually = dry run, result only as an artifact.
- `apps.yml` (tag `app-<id>-v*`): build the app, run its `prepare.py` (language pack), create the package, create the release, regenerate the catalog, sign it and replace it in the release `catalog`.
- Secrets: `MINISIGN_SECRET_KEY` (created with `tools/release/new_signing_key.py`: minisign format without a password, stored only as a secret, offline copy; the public key is in `keys/soundbar-release.pub` and is built into the updater and the App Manager at build time), Authenticode `WINDOWS_CERT_PFX_BASE64` + `WINDOWS_CERT_PASSWORD` (or later Azure Trusted Signing / an EV certificate in an HSM), later the ASIO SDK source.

### 11.6 Settings

Channel (stable/beta/nightly), mode (install automatically / download and ask / only notify / off), interval, skip version, Wi-Fi only, time window, proxy, restart time, delta on/off, driver updates on/off, automatic rollback on/off. Profiles, scenes, presets and settings live outside the version folders and survive every update; format changes migrate automatically with a backup copy.

---

## 12. Storage and persistence

| Location | Content |
|---|---|
| `C:\Program Files\SoundBar\` | `SoundBar.exe` (launcher), `app-<v>\` (per version, incl. `lang\en.json`), `driver\<driver version>\` |
| `C:\ProgramData\SoundBar\` | `install-state.json` (helper), driver state |
| `%APPDATA%\SoundBar\` | `settings.json`, `profiles\`, `scenes\`, `presets\`, `themes\`, `midi\`, `macros\` |
| `%LOCALAPPDATA%\SoundBar\` | `devices.json` (machine-specific device binding), `state\` (autosave, handover), `logs\`, `diagnostics\`, `updates\`, `apps\` (installed apps per version incl. the language pack, catalog cache, downloads) |
| `C:\Program Files\SoundBar\bundled-apps\` | app packages shipped with the installer (Macro Buttons, Device Checker, ASIO Bridge, Voicemeeter Import) |

Profiles carry `format_version`; loading an older version migrates it and first creates `*.bak-<timestamp>`. **Voicemeeter XML import:** mapping through the data model's `vm` names, entries that cannot be mapped end up in an import report. Real sample files are needed for the implementation (open question, deviations.md).

## 13. Project structure

```
SoundBar/
├─ version.json              app, driver and protocol versions
├─ CMakeLists.txt            core, engine, tools, tests (Windows + Linux)
├─ cmake/                    dependencies (pinned), compiler warnings
├─ keys/                     public release key (minisign)
├─ model/                    parameters.toml, features.toml, apps.toml, generate.py
├─ i18n/                     ui.toml, languages.toml, en.json (generated), <code>.json translations
├─ core/                     portable C++ core: data model, translations, update logic, later DSP/graph/VBAN/script
├─ engine/                   soundbar-engine (phase 2: Windows backends)
├─ tools/sbtool/             developer CLI (parameters, signatures, manifests)
├─ tools/release/            release scripts (manifest, assets, checksums)
├─ tests/                    unit tests (doctest), data/ = signed test data (make_vectors.py)
├─ ui/                       web UI (after design approval)
├─ shell/                    UI host Win32 + WebView2
├─ launcher/                 SoundBar.exe (launcher)
├─ helper/                   helper service
├─ driver/                   sbaudio.sys (WDK)
├─ asio/                     virtual ASIO driver
├─ remote/                   remote DLL (C ABI)
├─ apps/                     official apps (per folder: app.toml, README.md, CHANGELOG.md, icon.svg, params.toml, code, UI part, assets); so far sb.soundboard and sb.language-pack
├─ sdk/                      module interface (C ABI) and UI extension API for apps
├─ installer/                Inno Setup script
├─ docs/                     architecture, references, translations, design
└─ .github/workflows/        ci.yml, apps.yml, release.yml
```

## 14. Quality assurance

| Level | Content |
|---|---|
| Unit tests (core, Linux + Windows) | data model, feature switches, SemVer, SHA-256, minisign, manifest delta, rollback logic, translations (fallback chain, plural rules); from phase 2/4: EQ curves against analytic values, compressor curve, bus mode matrices, resampler frequency response/aliasing, drift controller, VBAN encoding, script parser |
| Translations | generator checks keys, placeholders and plural forms of every language in CI; pseudo-localization (long strings, RTL) in the UI tests |
| Sanitizers | ASan/UBSan, ThreadSanitizer, RealtimeSanitizer (Clang) for the core's real-time path |
| Integration | loopback latency measurement (impulse → cable → cross-correlation), unplugging/plugging devices, engine handover on update, profile migration with golden files |
| UI | component tests, Playwright against a mock engine, screenshot comparison, axe-core |
| Driver | section 6.7 |
| Endurance | 24 h with the default layout, the dropout log must be empty |

## 15. Risks and open points

| Risk | Impact | Countermeasure |
|---|---|---|
| EV certificate and Partner Center account missing | driver only usable in test signing mode | apply early; until then develop with test signing |
| Kernel driver bugs | blue screen for the user | Driver Verifier, IOCTL fuzzing, long beta |
| The undocumented app routing interface changes | app routing fails | own switch, version detection, fallback to process loopback |
| Kernel Streaming is device-specific | single devices unstable | after WASAPI/ASIO, device exception list |
| DPC latency of bad drivers on user PCs | dropouts despite a correct engine | diagnostics with the cause, the auto latency test suggests a safe buffer |
| WebView2 memory use | criticism on weak PCs | UI can be closed, engine lean |
| Voicemeeter behavior not publicly documented (Swift, loopback, bus mode coefficients, reverb presets) | deviations in details | assumptions documented, coefficients editable in expert mode; comparison measurements with the original by the client |
| Machine translations without native review | awkward or wrong wording in some languages | English fallback per string, community corrections through the language pack, review status per language in translations.md |
| ASIO SDK license | must not go into the public repo | secret-protected download in CI |
| Plugin crashes (VST3) | engine crash | state snapshots, later a plugin sandbox |

## 16. Phase plan

| Phase | Content | Working state at the end |
|---|---|---|
| **1** | Architecture, data model + generator, feature catalog, App Manager specification + app catalog, package and catalog tools, project scaffold, core with update logic, AppHost and catalog client (core), translations + language pack, CI and release workflows, design drafts | generator + core tests green; `sbtool` shows all parameters/switches; the release workflow creates a signed manifest; the app workflow creates a package + catalog; language pack ready to publish |
| **2** | Engine: WASAPI shared/exclusive, MME, DS, KS, ASIO; clock/drift/resampler; base mixer with matrix; free rate and buffer; control protocol; updater client (Windows); launcher + helper (updates); integrate the AppHost and catalog client from the core into the engine | the engine mixes real devices, controllable with `sbtool`; first delivery as an update; first test app installable |
| **3** | Driver: 1 cable in test signing → VAIO pairs + extra cables + Hi-Fi cable; virtual ASIO; Device Checker; ASIO Bridge | virtual devices visible in Windows, audio flows, latency measured |
| **4** | Strip and bus DSP, bus modes, master EQ, limiter, Intellipan, voice modeler, karaoke | full console without effects |
| **5** | Reverb, multitap delay, multiband, FX1/FX2, recorder/player, VBAN (audio, text, MIDI, serial, video) | recording and network checked against VBAN peers |
| **6** | MIDI, macro buttons, remote DLL, web remote, MQTT, hotkeys | remote control complete |
| **7** | UI polish (simple/expert/compact), profiles, installer, signing; remaining apps per [app-catalog.md](app-catalog.md) (column "Phase") | release candidate |

The UI grows from phase 2 on (after the drafts are approved); phase 7 is polish, not a first build. After every phase: a done/open list and an update of [deviations.md](deviations.md).
