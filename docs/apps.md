# KlangWerk – App-Manager

Stand: 2026-12-05 · Phase 1 · Status: **Entwurf zur Freigabe**

Der App-Manager ersetzt den reinen Feature-Manager. Er ist die eine Stelle in KlangWerk, an der alle Funktionen verwaltet werden:

- **Eingebaute Funktionen** (Grundumfang) werden nur ein- und ausgeschaltet.
- **Apps** (Zusatzfunktionen) liegen auf GitHub und werden mit einem Knopf installiert, aktualisiert, eingestellt und entfernt – wie Apps in einem Store, aber ohne Konto, ohne Shop-Server und ohne Neuinstallation von KlangWerk.

Welche Funktion eingebaut ist und welche als App kommt, steht in [apps-katalog.md](apps-katalog.md) (aus `model/apps.toml` erzeugt).

---

## 1. Begriffe

| Begriff | Bedeutung |
|---|---|
| **App** | Zusatzfunktion mit eigener ID (`kw.voice-tools`), eigener Version (SemVer) und eigenem Lebenszyklus |
| **Paket** (`.kwapp`) | ZIP-Datei mit Manifest `klangwerk-app.json` und den Dateien der App |
| **Katalog** (`catalog.json`) | signierte Liste aller verfügbaren Apps und Versionen mit Download-Adressen und Prüfsummen |
| **Quelle** | Ort, an dem der Katalog liegt. Standard: das KlangWerk-Repository auf GitHub |
| **Komponente** | Teil einer App: Audio-Modul, Dienst, UI-Teil, Parameter/Schalter, Assets |
| **Vorinstalliert** | App, deren Paket dem Installer beiliegt (Werkzeuge des Voicemeeter-Umfangs) |

---

## 2. Bedienung

### 2.1 Aufbau der Seite „Apps“

```
┌ Filter ─────────────┬ Liste ───────────────────────────────────────┬ Details ───────────────────────┐
│ Alle             21 │ Suche …                       Sortierung ▾   │ Stimm-Werkzeuge         1.0.0  │
│ Installiert       5 │──────────────────────────────────────────────│ KlangWerk · Audio-Module       │
│ Updates           1 │ ◆ Macro-Buttons    Steuerung 1.2.0  [Öffnen] │ [Installieren]  1,8 MB         │
│ Verfügbar        16 │ ◆ Stimm-Werkzeuge  Stimme    1.0.0  [Instal.]│ Übersicht│Einstellungen│Funk-│
│ Eingebaut        88 │ ◆ KI-Rauschfilter  Stimme   ▓▓▓░ 12/31 MB ✕ │ tionen│Änderungen│Berechtig.   │
│─────────────────────│ ◆ Szenen           Komfort  1.0.0→1.1.0 [Akt]│ …                              │
│ Kategorien …        │ …                                            │                                │
│ Quelle: offiziell,  │                                              │                                │
│ signiert, 14:02     │                                              │                                │
└─────────────────────┴──────────────────────────────────────────────┴────────────────────────────────┘
 Statusleiste: Katalog 05.12.2026 14:02 · 20 Apps · 1 Update · 48 000 Hz · 256 smp · 5,3 ms · CPU 6 %
```

- **Liste statt Kachelwand** (Design-Regel 0c): eine Zeile je App mit Symbol, Name, Kurzbeschreibung, Kategorie, Version, Größe, Zustand und genau einem Hauptknopf.
- **Filter:** Alle · Installiert · Updates · Verfügbar · Eingebaut; Kategorien; Suche über Name, Beschreibung und Funktions-IDs.
- **Eingebaut** zeigt die eingebauten Funktionen mit ihren Schaltern (bisherige Seite „Funktionen“), gruppiert, mit Suchfeld und Ein-Satz-Erklärung.
- **Details** rechts, Reiter:
  - *Übersicht*: Beschreibung (Markdown aus dem Paket), Herausgeber, Größe, Voraussetzungen, Abhängigkeiten.
  - *Einstellungen*: automatisch aus den Parameterdefinitionen der App erzeugt (Regler wie überall: Doppelklick = Standard, Rechtsklick = exakte Eingabe, Shift + Mausrad = fein), plus eigene Einstellungsseite, falls die App eine mitbringt.
  - *Funktionen*: Schalter der App-Funktionen mit Ebenen (global / Kanal / Bus / Szene).
  - *Änderungen*: Changelog aller Versionen.
  - *Berechtigungen*: was die App darf (Abschnitt 6) – vor der Installation sichtbar.

### 2.2 Zustände und Knöpfe

| Zustand | Hauptknopf | Weitere Aktionen |
|---|---|---|
| verfügbar | **Installieren** | – |
| wird geladen | Fortschritt (MB, Restzeit), **Abbrechen** | – |
| installiert, an | **Öffnen** (App mit eigenem Fenster) bzw. Schalter | Einstellungen, Ausschalten, Entfernen, Version wählen |
| installiert, aus | **Einschalten** | Entfernen |
| Update verfügbar | **Aktualisieren** | Version überspringen, Änderungen ansehen |
| inkompatibel | (kein Knopf) Hinweis „braucht KlangWerk ≥ 2.1“ | KlangWerk-Update anbieten |
| beschädigt | **Reparieren** | Entfernen |

Installieren und Aktualisieren laufen im Hintergrund; die Seite darf verlassen werden. Kein Popup unterbricht die Arbeit. Rückfragen gibt es nur bei:
- **Abhängigkeiten:** „Szenen-Automatik braucht ‚Szenen‘. Beide installieren?“
- **Berechtigungen**, die über Audioverarbeitung hinausgehen (Netzwerk, globale Tasten, Programme starten, Bildschirm).
- **Entfernen:** „Einstellungen behalten?“ (Standard: ja).

### 2.3 Profile mit einem Klick

Ein Profil („Minimal“, „Voicemeeter-Potato-Umfang“, „Streamer“, „Alles an“) schaltet eingebaute Funktionen und listet die Apps, die zum Profil gehören. Fehlen Apps, zeigt der App-Manager „3 Apps fehlen für ‚Streamer‘ – alle installieren (24 MB)“.

### 2.4 Automatische App-Updates

Einstellung je App und global: automatisch installieren / laden und fragen / nur melden / aus (Standard wie KlangWerk-Updates: laden und fragen). App-Updates sind unabhängig von KlangWerk-Updates.

---

## 3. Aufbau einer App

Eine App enthält einen oder mehrere dieser Teile:

| Komponente | Was | Läuft in | Beispiel |
|---|---|---|---|
| **Audio-Modul** | DLL mit stabiler C-Schnittstelle; registriert Knotentypen für Strip, Bus, Quelle, Senke oder Analyse | Engine-Prozess, Echtzeit-Graph | De-Esser, KI-Rauschfilter, HRTF |
| **Dienst** | eigenes Programm, spricht das Steuerprotokoll mit einem App-Token | eigener Prozess, von der Engine gestartet und überwacht | MQTT, Web-Fernsteuerung, Szenen-Automatik, ASIO-Bridge |
| **UI-Teil** | Web-Bundle (ES-Modul): Einstellungsseite, Ansichten, Abschnitte im Kanal-Inspektor, eigene Fenster | KlangWerk-Oberfläche, abgeschottet in eigenem Ursprung | Spektrogramm, Macro-Grid |
| **Parameter** | `params.toml` im Format von `model/parameters.toml` | Datenmodell (zur Laufzeit zusammengeführt) | `strip[].deesser.freq` |
| **Schalter** | `features.toml` im Format von `model/features.toml` | Funktionsschalter | `strip.deesser` |
| **Assets** | Modelle, HRTF-/SOFA-Dateien, Symbole, Übersetzungen | – | RNNoise-Gewichte |

Paketinhalt:

```
kw.voice-tools-1.0.0.kwapp  (ZIP)
├─ klangwerk-app.json        Manifest (Abschnitt 4) inkl. Dateiliste mit SHA-256
├─ README.md                 Beschreibung für den Reiter „Übersicht“
├─ CHANGELOG.md
├─ icon.svg
├─ params.json               aus params.toml erzeugt
├─ features.json             aus features.toml erzeugt
├─ engine/voice_tools.dll    Audio-Modul (x64), Authenticode-signiert
├─ service/…                 Dienst (falls vorhanden)
├─ ui/index.js, ui/…         UI-Teil
└─ assets/…
```

---

## 4. Manifest `klangwerk-app.json`

```json
{
  "format": 1,
  "id": "kw.voice-tools",
  "name": "Stimm-Werkzeuge",
  "version": "1.0.0",
  "summary": "De-Esser, Expander, Exciter und Sättigung für Sprachkanäle.",
  "publisher": "KlangWerk",
  "category": "voice",
  "icon": "icon.svg",
  "license": "siehe Repository",
  "homepage": "https://github.com/Kuschel-code/KlangWerk/tree/main/apps/kw.voice-tools",
  "requires": {
    "klangwerk": ">=2.0.0 <3.0.0",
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
    "ui":      { "entry": "ui/index.js", "settings_page": false, "inspector": ["strip"] }
  },
  "permissions": ["audio.process"],
  "files": [
    { "path": "engine/voice_tools.dll", "size": 412160, "sha256": "…" },
    { "path": "ui/index.js",            "size":  18311, "sha256": "…" }
  ]
}
```

Regeln:
- `id`: Kleinbuchstaben, Ziffern, Punkt, Bindestrich; offizielle Apps beginnen mit `kw.`.
- `version`: SemVer; Vorabversionen (`-beta.1`) erscheinen nur im Beta-/Nightly-Kanal.
- `requires.klangwerk`: SemVer-Bereich. Passt er nicht, wird die App als „inkompatibel“ angezeigt, nicht versteckt.
- `files`: jede Datei mit Größe und SHA-256 – Grundlage für Installationsprüfung und „Reparieren“.

---

## 5. Katalog und Ablage auf GitHub

### 5.1 Ablage

Alles liegt im KlangWerk-Repository (einstellbar, `update.repo`):

| Was | Wo |
|---|---|
| Quellcode der offiziellen Apps | `apps/<id>/` im Repository |
| App-Paket einer Version | Release `app-<id>-v<version>`, Assets: `<id>-<version>.kwapp`, `klangwerk-app.json` |
| Katalog | Release `catalog` (fortlaufend ersetzt, als Vorabversion markiert), Assets: `catalog.json`, `catalog.json.minisig` |

Der App-Manager lädt nur über feste Download-Adressen:

```
https://github.com/<owner>/<repo>/releases/download/catalog/catalog.json
https://github.com/<owner>/<repo>/releases/download/catalog/catalog.json.minisig
https://github.com/<owner>/<repo>/releases/download/app-<id>-v<version>/<id>-<version>.kwapp
```

Release-Downloads zählen nicht gegen das API-Limit von GitHub; ein Token ist nicht nötig. Der Katalog wird mit `If-None-Match` (ETag) abgefragt: beim Öffnen der Seite, beim Start und im Update-Intervall.

### 5.2 Katalog `catalog.json`

```json
{
  "format": 1,
  "sequence": 42,
  "generated": "2026-12-05T14:02:11Z",
  "source": "Kuschel-code/KlangWerk",
  "categories": { "voice": "Stimme", "analysis": "Analyse" },
  "apps": [
    {
      "id": "kw.voice-tools",
      "name": "Stimm-Werkzeuge",
      "summary": "De-Esser, Expander, Exciter und Sättigung für Sprachkanäle.",
      "category": "voice",
      "publisher": "KlangWerk",
      "preinstalled": false,
      "versions": [
        {
          "version": "1.0.0",
          "released": "2026-12-05T13:58:40Z",
          "requires": { "klangwerk": ">=2.0.0 <3.0.0", "module_abi": 1, "control_protocol": 1, "platform": "windows-x64" },
          "depends": [],
          "permissions": ["audio.process"],
          "package": { "url": "https://github.com/…/kw.voice-tools-1.0.0.kwapp", "size": 1843302, "sha256": "…" },
          "manifest_sha256": "…",
          "changelog": "Erste Version."
        }
      ]
    }
  ]
}
```

- **Vertrauensanker** ist die minisign-Signatur des Katalogs (öffentlicher Schlüssel in KlangWerk eingebaut). Prüfsummen der Pakete stehen im signierten Katalog; ein manipuliertes Paket fällt beim Laden durch.
- **`sequence`** steigt mit jedem Katalog. Der App-Manager merkt sich den höchsten gesehenen Wert und lehnt ältere Kataloge ab (Schutz gegen das Wiedereinspielen alter, verwundbarer Versionen).
- Je App stehen die letzten fünf Versionen im Katalog (für Kompatibilität und manuelles Zurückgehen).

### 5.3 Weitere Quellen

Standard: nur der offizielle Katalog. Im Expertenmodus lassen sich weitere Quellen eintragen (URL + öffentlicher minisign-Schlüssel des Herausgebers). Apps aus solchen Quellen tragen sichtbar den Herausgeber und eine Warnung. Unsignierte Pakete werden nie installiert.

---

## 6. Sicherheit und Berechtigungen

**Vertrauenskette:** eingebauter Schlüssel → signierter Katalog → SHA-256 des Pakets → SHA-256 jeder Datei im Manifest → Authenticode der DLL/EXE (sobald das Zertifikat vorhanden ist).

| Berechtigung | Bedeutung | Durchgesetzt? |
|---|---|---|
| `audio.process` | Audio im Engine-Prozess verarbeiten (Audio-Modul) | nein – ein Modul läuft mit voller Vertrauensstufe im Engine-Prozess; deshalb nur signierte Apps |
| `control.read` | Mixer-Zustand lesen | ja, über die Token-Rechte des Dienstes |
| `control.write` | Parameter ändern | ja |
| `control.commands` | Befehle wie Profil laden, Engine neu starten | ja |
| `audio.apps` | Ton anderer Apps abgreifen / App-Zuordnung in Windows ändern | angezeigt |
| `network.lan` | im Heimnetz senden/empfangen | angezeigt; später AppContainer |
| `network.internet` | Internetzugriff | angezeigt; später AppContainer |
| `input.hotkeys` | globale Tastenkürzel | angezeigt |
| `input.send_keys` | Tastendrücke an andere Programme senden | angezeigt |
| `device.gamepad`, `device.hid`, `device.serial`, `device.midi` | Eingabe-/Schnittstellengeräte | angezeigt |
| `process.watch` | erkennen, welche Programme laufen | angezeigt |
| `process.launch` | Programme starten | angezeigt |
| `screen.capture` | Bildschirm aufnehmen | angezeigt |
| `files.user` | Dateien in Dokumente/Aufnahmen lesen und schreiben | angezeigt |
| `asio.device` | eigenen ASIO-Treiber laden | angezeigt |
| `system.devices` | virtuelle Geräte über den Helfer-Dienst konfigurieren | ja, der Helfer prüft jeden Befehl |

„Angezeigt“ heißt: vor der Installation sichtbar und bestätigt, aber in Phase 2 technisch nicht erzwungen. Dienste sollen später in einem AppContainer laufen; dann werden Netzwerk und Dateizugriff erzwungen.

Weitere Regeln:
- Installieren, Aktualisieren und Entfernen nur aus der lokalen Oberfläche, nie über Fernsteuerung (Web, MQTT, VBAN-Text, Remote-API).
- Apps liegen im Benutzerprofil (`%LOCALAPPDATA%\KlangWerk\apps\`) und werden nur von der Engine (ohne erhöhte Rechte) geladen. Kein Admin nötig, keine UAC-Abfrage.
- Ein Dienst bekommt beim Start ein Token, das nur seine Rechte trägt; es gilt nur für diese Engine-Sitzung.

---

## 7. Lebenszyklus

### 7.1 Installieren

1. Voraussetzungen prüfen (`requires`), Abhängigkeiten auflösen (Reihenfolge, Kreise abgelehnt), Berechtigungen anzeigen.
2. Paket nach `apps\downloads\` laden (fortsetzbar), SHA-256 gegen Katalog prüfen.
3. Entpacken nach `apps\<id>\<version>.staging\`, jede Datei gegen das Manifest prüfen, Authenticode prüfen.
4. Atomar umbenennen in `apps\<id>\<version>\`, Eintrag in `apps\installed.json`.
5. Aktivieren ohne Engine-Neustart: Parameter und Schalter zusammenführen, Audio-Modul laden (neues Render-Programm mit Überblendung), Dienst starten, UI-Teil laden.

### 7.2 Aktualisieren

Wie Installieren in einen neuen Versionsordner. Dann Umschalten: altes Modul aus dem Graph nehmen und neues einsetzen (Überblendung), Dienst neu starten, UI neu laden. Einstellungen bleiben; ändert sich das Parameterformat, migriert die App selbst (Versionsnummer in `params.json`). Startet die neue Version nicht sauber (Modul meldet Fehler, Dienst stürzt zweimal ab), schaltet der App-Manager automatisch auf die vorherige Version zurück und markiert die neue als defekt. Die vorherige Version bleibt liegen, bis die neue 30 s fehlerfrei lief.

### 7.3 Aus, Entfernen, Reparieren

- **Aus:** Modul aus dem Graph, Dienst beenden, UI entladen; Dateien und Einstellungen bleiben.
- **Entfernen:** wie „Aus“, dann Versionsordner löschen; Einstellungen auf Wunsch behalten (Standard).
- **Reparieren:** alle Dateien gegen das Manifest prüfen, fehlerhafte neu laden.

### 7.4 Vorinstallierte Apps

Der Installer legt die Pakete von Macro-Buttons, Device-Checker, ASIO-Bridge und Voicemeeter-Import nach `Program Files\KlangWerk\bundled-apps\`. Beim ersten Start installiert der App-Manager sie aus diesen Paketen (ohne Internet). Danach werden sie wie alle Apps über den Katalog aktualisiert und lassen sich entfernen.

### 7.5 KlangWerk-Update und Apps

Vor einem KlangWerk-Update prüft der Updater, ob alle installierten Apps mit der neuen Version zusammenpassen (`requires`). Passt eine nicht und gibt es keine passende App-Version im Katalog, wird das gemeldet und die App nach dem Update ausgeschaltet statt geladen – KlangWerk startet in jedem Fall.

### 7.6 Ohne Internet

Installierte Apps funktionieren ohne Internet. Ein `.kwapp` lässt sich per Drag & Drop installieren, wenn die Signatur `.kwapp.minisig` daneben liegt und zu einer vertrauten Quelle gehört.

---

## 8. Schnittstellen für Apps

### 8.1 Audio-Modul (C-ABI)

Header: [sdk/include/klangwerk/kw_module.h](../sdk/include/klangwerk/kw_module.h) (ABI 1). Geladen, geprüft (ABI, App-ID, Version laut Manifest) und verwaltet vom AppHost in [core/include/kw/apphost.hpp](../core/include/kw/apphost.hpp); ein Beispielmodul liegt in `tests/modules/example_module.c`. Gekürzt:

```c
#define KW_MODULE_ABI 1

typedef struct kw_host { uint32_t abi; void* user; void (*log)(void* user, int level, const char* msg); } kw_host;

typedef struct kw_process_ctx {
    const float* const* in;  float* const* out;
    uint32_t frames, channels;
    const float* params;                      /* Werte des Parameterbereichs, von der Engine geglättet */
    uint64_t sample_time;
} kw_process_ctx;

typedef struct kw_node_type {
    const char* id;                           /* "deesser" */
    const char* name;                         /* "De-Esser" */
    uint32_t    slot;                         /* KW_SLOT_STRIP | _BUS | _SOURCE | _SINK | _ANALYZER */
    const char* params_scope;                 /* "strip[].deesser" */
    void*    (*create)(const kw_host*);                                  /* nicht Echtzeit */
    void     (*destroy)(void* self);                                     /* nicht Echtzeit */
    int      (*prepare)(void* self, double sr, uint32_t max_frames, uint32_t channels); /* darf allokieren */
    void     (*process)(void* self, const kw_process_ctx* ctx);          /* Echtzeit: keine Allokation, keine Sperren */
    uint32_t (*latency)(void* self);
    void     (*reset)(void* self);
} kw_node_type;

typedef struct kw_module_info {
    uint32_t abi; const char* app_id; const char* version;
    uint32_t node_type_count; const kw_node_type* node_types;
} kw_module_info;

__declspec(dllexport) const kw_module_info* kw_module_get(uint32_t host_abi);
```

Für Module gelten dieselben Echtzeitregeln wie für die Engine (architektur.md 5.1). Debug-Builds der Engine prüfen sie auch für Module.

### 8.2 Dienst

- Start durch die Engine mit Umgebungsvariablen `KLANGWERK_PIPE` und `KLANGWERK_APP_TOKEN`; Abbruch und Neustart überwacht die Engine (zweiter Absturz in 60 s → App aus, Meldung).
- Spricht das Steuerprotokoll (architektur.md 7.2) mit den Rechten seines Tokens.
- Darf in jeder Sprache geschrieben sein (C++, Rust, Go, .NET, Node) – nur das Protokoll zählt.

### 8.3 UI-Teil

- Wird in einem abgeschotteten Rahmen mit eigenem Ursprung geladen (`https://<app-id>.apps.klangwerk.local/`, WebView2-Ordnerzuordnung).
- Bekommt über eine Nachrichtenbrücke: Parameter lesen/setzen/abonnieren (nur eigene Bereiche und erlaubte Lesebereiche), Theme-Variablen, Sprache, Fenster/Panels öffnen.
- Erweiterungspunkte, im Manifest unter `components.ui` angemeldet: Einstellungsseite (`settings_page`), Abschnitt im Kanal- oder Bus-Inspektor (`inspector`), eigene Ansicht (`views`, z. B. Spektrogramm oder die Pads des Soundboards), eigenes Fenster (`windows`, z. B. Macro-Buttons), Leiste im Pult (`console_bar`, z. B. Soundboard-Pads unter den Kanälen).

### 8.4 Parameter- und Schalter-Namensraum

- Globale App-Einstellungen unter `app.<id>.*`. Offizielle Apps dürfen stattdessen einen Bereich auf oberster Ebene nutzen, den der Katalog für sie reserviert (z. B. `macro.*`, `replay.*`, `soundboard.*`).
- Module unter `strip[].<modul>.*` bzw. `bus[].<modul>.*`; der Modulname ist im Katalog für die App reserviert. Kollidiert ein Name, wird die Installation abgelehnt.
- Die geplanten Parameter der offiziellen Apps stehen vorerst in `model/parameters.toml` (Spalte „App“ in der Referenz). Sobald eine App ihren Ordner unter `apps/` bekommt, ziehen ihre Definitionen dorthin um – mit unveränderten Pfaden.

---

## 9. Werkzeuge und Pipeline

| Werkzeug | Zweck |
|---|---|
| `model/generate.py` | prüft Parameter, Schalter und App-Katalog gemeinsam, dazu jede `apps/<id>/app.toml` gegen den Katalog; erzeugt `apps-katalog.md` |
| `tools/release/make_app_package.py` | baut aus `apps/<id>/app.toml` und einem Ordner mit gebauten Dateien das `.kwapp` und `klangwerk-app.json` |
| `tools/release/make_catalog.py` | baut aus den Manifesten aller App-Releases den `catalog.json` (Sequenz +1) |
| `.github/workflows/apps.yml` | Tag `app-<id>-v<version>` → bauen, packen, Release anlegen; danach alle App-Releases mit `gh` einsammeln, Katalog neu erzeugen, signieren, im Release `catalog` ersetzen |

Eine neue App-Version veröffentlichen:

```bash
git tag app-kw.voice-tools-v1.0.0
```

```bash
git push origin app-kw.voice-tools-v1.0.0
```

## 10. Offene Punkte

- Endgültige Aufteilung eingebaut/App – Vorschlag in [apps-katalog.md](apps-katalog.md), Freigabe durch den Auftraggeber.
- Sollen später auch Apps anderer Herausgeber möglich sein (eigene Quellen)? Technisch vorgesehen, Standard aus.
- AppContainer-Isolation für Dienste (Netzwerk-/Dateirechte erzwingen) – nach Phase 6.
