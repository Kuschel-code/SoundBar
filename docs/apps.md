# SoundBar – App Manager

Status: 2026-12-05 · phase 1 · **draft for approval**

The App Manager replaces the plain feature manager. It is the one place in SoundBar where all features are managed:

- **Built-in features** (the base scope) are only switched on and off.
- **Apps** (extra features) live on GitHub and are installed, updated, configured and removed with one button – like apps in a store, but without an account, without a shop server and without reinstalling SoundBar.

Which feature is built in and which comes as an app is listed in [app-catalog.md](app-catalog.md) (generated from `model/apps.toml`).

The alpha catalog contains 15 packages. The App Manager also shows six built-in tools under its Built in filter. Voicemeeter Import needs its package in the alpha even though the model lists it as part of the planned base scope. VST3 Plug-ins are planned and have no published package.

The Language Pack shipped in the installer can be installed from the App Manager or selected during setup with no network. SoundBar uses it when its version is at least as recent as the compatible catalog version. Downloaded packages still use the signed catalog and the package checksums.

---

## 1. Terms

| Term | Meaning |
|---|---|
| **App** | extra feature with its own ID (`sb.voice-tools`), its own version (SemVer) and its own life cycle |
| **Package** (`.sbapp`) | ZIP file with the manifest `soundbar-app.json` and the files of the app |
| **Catalog** (`catalog.json`) | signed list of all available apps and versions with download addresses and checksums |
| **Source** | where the catalog lives. Default: the SoundBar repository on GitHub |
| **Component** | part of an app: audio module, service, UI part, language data, parameters/switches, assets |
| **Preinstalled** | app whose package ships with the installer (tools of the Voicemeeter scope) |

---

## 2. Usage

### 2.1 Layout of the "Apps" page

```
┌ Filters ────────────┬ List ────────────────────────────────────────┬ Details ───────────────────────┐
│ All              22 │ Search …                        Sort by ▾    │ Voice Tools             1.0.0  │
│ Installed         5 │──────────────────────────────────────────────│ SoundBar · Audio modules       │
│ Updates           1 │ ◆ Macro Buttons    Control  1.2.0   [Open]   │ [Install]  1.8 MB              │
│ Available        17 │ ◆ Voice Tools      Voice    1.0.0  [Install] │ Overview│Settings│Features│    │
│ Built in         88 │ ◆ AI Noise Filter  Voice   ▓▓▓░ 12/31 MB ✕  │ Changes│Permissions            │
│─────────────────────│ ◆ Scenes           Comfort  1.0.0→1.1.0 [Upd]│ …                              │
│ Categories …        │ …                                            │                                │
│ Source: official,   │                                              │                                │
│ signed, 14:02       │                                              │                                │
└─────────────────────┴──────────────────────────────────────────────┴────────────────────────────────┘
 Status bar: catalog 2026-12-05 14:02 · 22 apps · 1 update · 48 000 Hz · 256 smp · 5.3 ms · CPU 6 %
```

- **A list instead of a tile wall** (design rule 0c): one row per app with icon, name, summary, category, version, size, state and exactly one main button.
- **Filters:** All · Installed · Updates · Available · Built in; categories; search across name, summary and feature IDs.
- **Built in** shows the built-in features with their switches (formerly the "Features" page), grouped, with a search field and a one-sentence explanation.
- **Details** on the right, tabs:
  - *Overview*: description (Markdown from the package), publisher, size, requirements, dependencies.
  - *Settings*: generated automatically from the app's parameter definitions (controls as everywhere: double-click = default, right-click = exact input, Shift + mouse wheel = fine), plus the app's own settings page if it brings one.
  - *Features*: switches of the app's features with levels (global / channel / bus / scene).
  - *Changes*: changelog of all versions.
  - *Permissions*: what the app may do (section 6) – visible before installing.

### 2.2 States and buttons

| State | Main button | Other actions |
|---|---|---|
| available | **Install** | – |
| downloading | progress (MB, time left), **Cancel** | – |
| installed, on | **Open** (app with its own window) or switch | settings, switch off, remove, choose version |
| installed, off | **Switch on** | remove |
| update available | **Update** | skip version, view changes |
| incompatible | (no button) note "needs SoundBar ≥ 1.1" | offer a SoundBar update |
| damaged | **Repair** | remove |

Installing and updating run in the background; the page may be left. No popup interrupts work. There are questions only for:
- **Dependencies:** "Scene automation needs 'Scenes'. Install both?"
- **Permissions** beyond audio processing (network, global keys, launching programs, screen).
- **Removing:** "Keep settings?" (default: yes).

### 2.3 Profiles with one click

A profile ("Minimal", "Voicemeeter Potato scope", "Streamer", "Everything on") switches built-in features and lists the apps that belong to the profile. If apps are missing, the App Manager shows "3 apps are missing for 'Streamer' – install all (24 MB)".

### 2.4 Automatic app updates

Setting per app and globally: install automatically / download and ask / only notify / off (default as for SoundBar updates: download and ask). App updates are independent of SoundBar updates.

---

## 3. Structure of an app

An app contains one or more of these parts:

| Component | What | Runs in | Example |
|---|---|---|---|
| **Audio module** | DLL with a stable C interface; registers node types for strip, bus, source, sink or analysis | engine process, real-time graph | de-esser, AI noise filter, HRTF |
| **Service** | own program, speaks the control protocol with an app token | own process, started and supervised by the engine | MQTT, web remote, scene automation, ASIO Bridge |
| **UI part** | web bundle (ES module): settings page, views, sections in the channel inspector, own windows | SoundBar interface, isolated in its own origin | spectrogram, macro grid |
| **Language data** | folder with `languages.json` and one `<code>.json` per language ([i18n.md](i18n.md)) | loaded by the interface | language pack |
| **Parameters** | `params.toml` in the format of `model/parameters.toml` | data model (merged at runtime) | `strip[].deesser.freq` |
| **Switches** | `features.toml` in the format of `model/features.toml` | feature switches | `strip.deesser` |
| **Assets** | models, HRTF/SOFA files, icons | – | RNNoise weights |

Package content:

```
sb.voice-tools-1.0.0.sbapp  (ZIP)
├─ soundbar-app.json         manifest (section 4) incl. file list with SHA-256
├─ README.md                 description for the "Overview" tab
├─ CHANGELOG.md
├─ icon.svg
├─ params.json               generated from params.toml
├─ features.json             generated from features.toml
├─ engine/voice_tools.dll    audio module (x64), Authenticode signed
├─ service/…                 service (if any)
├─ ui/index.js, ui/…         UI part
├─ lang/…                    language data (if any)
└─ assets/…
```

---

## 4. Manifest `soundbar-app.json`

```json
{
  "format": 1,
  "id": "sb.voice-tools",
  "name": "Voice Tools",
  "version": "1.0.0",
  "summary": "De-esser, expander, exciter and saturation for voice channels.",
  "publisher": "SoundBar",
  "category": "voice",
  "icon": "icon.svg",
  "license": "see repository",
  "homepage": "https://github.com/Kuschel-code/SoundBar/tree/main/apps/sb.voice-tools",
  "requires": {
    "soundbar": ">=1.0.0 <2.0.0",
    "module_abi": 1,
    "control_protocol": 1,
    "platform": "windows-x64"
  },
  "depends": [],
  "provides": {
    "features": ["strip.deesser", "strip.expander", "strip.exciter", "strip.saturation"],
    "params": "params.json",
    "feature_defs": "features.json"
  },
  "components": {
    "engine":  { "module": "engine/voice_tools.dll" },
    "service": null,
    "ui":      { "entry": "ui/index.js", "settings_page": false, "inspector": ["strip"] },
    "lang":    null
  },
  "permissions": ["audio.process"],
  "files": [
    { "path": "engine/voice_tools.dll", "size": 412160, "sha256": "…" },
    { "path": "ui/index.js",            "size":  18311, "sha256": "…" }
  ]
}
```

Rules:
- `id`: lower-case letters, digits, dot, hyphen; official apps start with `sb.`.
- `version`: SemVer; pre-releases (`-beta.1`) only appear in the beta/nightly channel.
- `requires.soundbar`: SemVer range. If it does not match, the app is shown as "incompatible", not hidden.
- `components.lang.dir`: a folder instead of a file; it must contain at least one listed file.
- `files`: every file with size and SHA-256 – the basis for install verification and "Repair".

---

## 5. Catalog and storage on GitHub

### 5.1 Storage

Everything lives in the SoundBar repository (configurable, `update.repo`):

| What | Where |
|---|---|
| Source of the official apps | `apps/<id>/` in the repository |
| App package of a version | release `app-<id>-v<version>`, assets: `<id>-<version>.sbapp`, `soundbar-app.json` |
| Catalog | release `catalog` (replaced continuously, marked as pre-release), assets: `catalog.json`, `catalog.json.minisig` |

The App Manager only downloads from fixed addresses:

```
https://github.com/<owner>/<repo>/releases/download/catalog/catalog.json
https://github.com/<owner>/<repo>/releases/download/catalog/catalog.json.minisig
https://github.com/<owner>/<repo>/releases/download/app-<id>-v<version>/<id>-<version>.sbapp
```

Release downloads do not count against GitHub's API limit; no token is needed. The repository must be public for this. The catalog is requested with `If-None-Match` (ETag): when the page opens, at startup and in the update interval.

### 5.2 Catalog `catalog.json`

```json
{
  "format": 1,
  "sequence": 42,
  "generated": "2026-12-05T14:02:11Z",
  "source": "Kuschel-code/SoundBar",
  "categories": { "voice": "Voice", "analysis": "Analysis" },
  "apps": [
    {
      "id": "sb.voice-tools",
      "name": "Voice Tools",
      "summary": "De-esser, expander, exciter and saturation for voice channels.",
      "category": "voice",
      "publisher": "SoundBar",
      "preinstalled": false,
      "versions": [
        {
          "version": "1.0.0",
          "released": "2026-12-05T13:58:40Z",
          "requires": { "soundbar": ">=1.0.0 <2.0.0", "module_abi": 1, "control_protocol": 1, "platform": "windows-x64" },
          "depends": [],
          "permissions": ["audio.process"],
          "package": { "url": "https://github.com/…/sb.voice-tools-1.0.0.sbapp", "size": 1843302, "sha256": "…" },
          "manifest_sha256": "…",
          "changelog": "First version."
        }
      ]
    }
  ]
}
```

- The **trust anchor** is the catalog's minisign signature (public key built into SoundBar). Package checksums are in the signed catalog; a tampered package fails when it is downloaded.
- **`sequence`** rises with every catalog. The App Manager remembers the highest value it has seen and rejects older catalogs (protection against replaying old, vulnerable versions).
- The catalog holds the last five versions per app (for compatibility and manual rollback).
- App names and summaries in the catalog are English; the interface shows translations from the language pack (`app.<id>`, `app.<id>.summary`) when one is installed.

### 5.3 Other sources

Default: only the official catalog. In expert mode more sources can be added (URL + the publisher's public minisign key). Apps from such sources visibly carry their publisher and a warning. Unsigned packages are never installed.

---

## 6. Security and permissions

**Chain of trust:** built-in key → signed catalog → SHA-256 of the package → SHA-256 of every file in the manifest → Authenticode of the DLL/EXE (once the certificate is available).

| Permission | Meaning | Enforced? |
|---|---|---|
| `audio.process` | process audio in the engine process (audio module) | no – a module runs fully trusted in the engine process; that is why only signed apps are allowed |
| `control.read` | read the mixer state | yes, through the service's token rights |
| `control.write` | change parameters | yes |
| `control.commands` | commands such as loading a profile or restarting the engine | yes |
| `audio.apps` | capture audio of other apps / change app routing in Windows | shown |
| `network.lan` | send/receive on the home network | shown; later AppContainer |
| `network.internet` | internet access | shown; later AppContainer |
| `input.hotkeys` | global hotkeys | shown |
| `input.send_keys` | send key presses to other programs | shown |
| `device.gamepad`, `device.hid`, `device.serial`, `device.midi` | input/interface devices | shown |
| `process.watch` | detect which programs are running | shown |
| `process.launch` | launch programs | shown |
| `screen.capture` | capture the screen | shown |
| `files.user` | read and write files in Documents/Recordings | shown |
| `asio.device` | load its own ASIO driver | shown |
| `system.devices` | configure virtual devices through the helper service | yes, the helper checks every command |

"Shown" means: visible and confirmed before installing, but not technically enforced in phase 2. Services will later run in an AppContainer; then network and file access are enforced. The language pack needs no permission.

More rules:
- Installing, updating and removing only from the local interface, never through remote control (web, MQTT, VBAN text, remote API).
- Apps live in the user profile (`%LOCALAPPDATA%\SoundBar\apps\`) and are only loaded by the engine (without elevated rights). No admin needed, no UAC prompt.
- A service gets a token at startup that carries only its rights; it is valid only for this engine session.

---

## 7. Life cycle

### 7.1 Installing

1. Check the requirements (`requires`), resolve dependencies (order; cycles are rejected), show the permissions.
2. Download the package to `apps\downloads\` (resumable), check its SHA-256 against the catalog.
3. Unpack to `apps\<id>\<version>.staging\`, check every file against the manifest, check Authenticode.
4. Rename atomically to `apps\<id>\<version>\`, record it in `apps\installed.json`.
5. Activate without restarting the engine: merge parameters and switches, load the audio module (new render program with crossfade), start the service, load the UI part, load language data.

### 7.2 Updating

Like installing, into a new version folder. Then switch over: take the old module out of the graph and insert the new one (crossfade), restart the service, reload the UI. Settings stay; if the parameter format changes, the app migrates itself (version number in `params.json`). If the new version does not start cleanly (module reports an error, service crashes twice), the App Manager automatically switches back to the previous version and marks the new one as broken. The previous version is kept until the new one has run without errors for 30 s.

### 7.3 Off, remove, repair

- **Off:** module out of the graph, service stopped, UI unloaded; files and settings stay.
- **Remove:** like "Off", then delete the version folder; keep the settings if wanted (default).
- **Repair:** check all files against the manifest, download broken ones again.

### 7.4 Bundled packages

Nothing is installed at the first start. The installer puts the packages of Language Pack, DJ Decks, Soundboard and Noise Filter into `Program Files\SoundBar\bundled-apps\` (an update replaces them), so these apps can be installed without internet. After that they are updated through the catalog like all apps and can be removed.

### 7.5 SoundBar updates and apps

Before a SoundBar update the updater checks whether all installed apps fit the new version (`requires`). If one does not and the catalog has no matching app version, this is reported and the app is switched off after the update instead of being loaded – SoundBar starts in any case.

### 7.6 Without internet

Installed apps work without internet. An `.sbapp` can be installed by drag and drop if its signature `.sbapp.minisig` lies next to it and belongs to a trusted source.

---

## 8. Interfaces for apps

### 8.1 Audio module (C ABI)

Header: [sdk/include/soundbar/sb_module.h](../sdk/include/soundbar/sb_module.h) (ABI 1). Loaded, checked (ABI, app ID, version per manifest) and managed by the AppHost in [core/include/sb/apphost.hpp](../core/include/sb/apphost.hpp); an example module is in `tests/modules/example_module.c`. Shortened:

```c
#define SB_MODULE_ABI 1

typedef struct sb_host { uint32_t abi; void* user; void (*log)(void* user, int level, const char* msg); } sb_host;

typedef struct sb_process_ctx {
    const float* const* in;  float* const* out;
    uint32_t frames, channels;
    const float* params;                      /* values of the parameter scope, smoothed by the engine */
    uint64_t sample_time;
} sb_process_ctx;

typedef struct sb_node_type {
    const char* id;                           /* "deesser" */
    const char* name;                         /* "De-esser" */
    uint32_t    slot;                         /* SB_SLOT_STRIP | _BUS | _SOURCE | _SINK | _ANALYZER */
    const char* params_scope;                 /* "strip[].deesser" */
    void*    (*create)(const sb_host*);                                  /* not real-time */
    void     (*destroy)(void* self);                                     /* not real-time */
    int      (*prepare)(void* self, double sr, uint32_t max_frames, uint32_t channels); /* may allocate */
    void     (*process)(void* self, const sb_process_ctx* ctx);          /* real-time: no allocation, no locks */
    uint32_t (*latency)(void* self);
    void     (*reset)(void* self);
} sb_node_type;

typedef struct sb_module_info {
    uint32_t abi; const char* app_id; const char* version;
    uint32_t node_type_count; const sb_node_type* node_types;
} sb_module_info;

__declspec(dllexport) const sb_module_info* sb_module_get(uint32_t host_abi);
```

Modules follow the same real-time rules as the engine (architecture.md 5.1). Debug builds of the engine check them for modules too.

### 8.2 Service

- Started by the engine with the environment variables `SOUNDBAR_PIPE`, `SOUNDBAR_APP_ID` and `SOUNDBAR_APP_TOKEN`; the engine supervises exits and restarts (second crash within 60 s → app off, message).
- Speaks the control protocol (architecture.md 7.2) with the rights of its token.
- May be written in any language (C++, Rust, Go, .NET, Node) – only the protocol counts.

### 8.3 UI part

- Loaded in an isolated frame with its own origin (`https://<app-id>.apps.soundbar.local/`, WebView2 folder mapping).
- Gets through a message bridge: read/set/subscribe to parameters (only its own scopes and allowed read scopes), theme variables, the current language and writing direction, opening windows/panels.
- Extension points, declared in the manifest under `components.ui`: settings page (`settings_page`), section in the channel or bus inspector (`inspector`), own view (`views`, e.g. spectrogram or the soundboard pads), own window (`windows`, e.g. macro buttons), bar in the console (`console_bar`, e.g. soundboard pads below the channels).
- Apps bring their own translations as `lang/` data; the interface asks for strings by key just like SoundBar itself.

### 8.4 Parameter and switch namespace

- Global app settings under `app.<id>.*`. Official apps may use a top-level scope reserved for them by the catalog instead (e.g. `macro.*`, `replay.*`, `soundboard.*`).
- Modules under `strip[].<module>.*` or `bus[].<module>.*`; the module name is reserved for the app in the catalog. If a name collides, the installation is rejected.
- The planned parameters of the official apps are in `model/parameters.toml` for now (column "App" in the reference). As soon as an app gets its folder under `apps/`, its definitions move there – with unchanged paths.

---

## 9. Tools and pipeline

| Tool | Purpose |
|---|---|
| `model/generate.py` | validates parameters, switches, app catalog and translations together, plus every `apps/<id>/app.toml` against the catalog; generates `app-catalog.md` and `translations.md` |
| `tools/release/make_app_package.py` | builds the `.sbapp` and `soundbar-app.json` from `apps/<id>/app.toml` and a folder with built files |
| `apps/<id>/prepare.py` | optional: fills the stage folder with data files before packaging (language pack) |
| `tools/release/make_catalog.py` | builds `catalog.json` from the manifests of all app releases (sequence + 1) |
| `.github/workflows/apps.yml` | tag `app-<id>-v<version>` → build, prepare, package, create the release; then collect all app releases with `gh`, regenerate the catalog, sign it and replace it in the release `catalog` |

Publishing a new app version:

```bash
git tag app-sb.voice-tools-v1.0.0
```

```bash
git push origin app-sb.voice-tools-v1.0.0
```

## 10. Open points

- Final built-in/app split – proposal in [app-catalog.md](app-catalog.md), approval by the client.
- Should apps from other publishers be possible later (own sources)? Technically planned, off by default.
- AppContainer isolation for services (enforce network/file rights) – after phase 6.
