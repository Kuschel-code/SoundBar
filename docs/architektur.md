# KlangWerk – Architektur

Stand: 2026-12-05 · Zielversion 2.0.0-alpha.1 · Phase 1 (Architektur, Datenmodell, Gerüst)
Status: **Entwurf zur Freigabe** – Entscheidungen sind begründet, aber noch änderbar, bis Phase 2 startet.

Verwandte Dokumente:
- [datenmodell.md](datenmodell.md) – Entitäten, Profilformat, Adressierung, Bereiche
- [parameter-referenz.md](parameter-referenz.md) – alle Parameter mit Standard/Min/Max (generiert)
- [funktionen.md](funktionen.md) – alle Funktionsschalter mit Abhängigkeiten und Profilen (generiert)
- [apps.md](apps.md) – App-Manager: Apps aus GitHub installieren, aktualisieren, einstellen; Paket- und Katalogformat
- [apps-katalog.md](apps-katalog.md) – die geplanten offiziellen Apps (generiert)
- [abweichungen.md](abweichungen.md) – Abweichungen vom Original und dokumentierte Annahmen
- [design/](design/) – Entwürfe des Hauptpults (Freigabe vor UI-Bau)

---

## 0. Kurzfassung

KlangWerk besteht aus einem eigenen Kerneltreiber und vier Programmen:

| Baustein | Datei | Läuft als | Aufgabe |
|---|---|---|---|
| Treiber | `kwaudio.sys` | Kernel (PortCls/WaveRT) | alle virtuellen Geräte: VAIO-Ein-/Ausgänge, Kabel, Hi-Fi-Kabel – dynamisch an/aus |
| Engine | `klangwerk-engine.exe` | Hintergrundprozess in der Benutzersitzung | Echtzeit-Mixer, Geräte-I/O, DSP, VBAN, MIDI, Recorder, Remote-API, Tray-Symbol |
| Oberfläche | `klangwerk-ui.exe` | normales Fenster (Win32 + WebView2) | Pult, Einstellungen, Editoren; darf jederzeit geschlossen werden |
| Helfer | `klangwerk-helper.exe` | Windows-Dienst (SYSTEM) | nur privilegierte Arbeit: Treiber installieren/aktualisieren, App-Updates einspielen, Registry |
| Virtueller ASIO | `klangwerk_asio64.dll` / `klangwerk_asio32.dll` | in der DAW geladen | ASIO-Zugang zu VAIO-Geräten und Patch-Insert |
| App-Manager | – | Engine-Teil „AppHost“ + UI-Seite „Apps“ | Zusatzfunktionen als Apps von GitHub installieren, aktualisieren, einstellen, entfernen |

Alles hängt an **einem** Datenmodell: `model/parameters.toml` (jeder Parameter mit Standard = Voicemeeter-Wert, Bereich, technischer Grenze, Schritt, Einheit, Neustart-Bedarf) und `model/features.toml` (jeder Funktionsschalter mit Abhängigkeiten und Profilen). Daraus werden C++-Tabellen, UI-JSON und die Referenzdokumentation erzeugt. Kein Wert ist im Code fest verdrahtet.

Die wichtigsten Entscheidungen (Begründung in Abschnitt 4):

1. **Engine in eigenem C++20**, kein Framework im Audiopfad.
2. **UI als WebView2-Anwendung (TypeScript + Svelte)**, nicht JUCE/Qt/WinUI 3 – vor allem, weil dieselbe Oberfläche auch die Handy-Fernsteuerung ist und Themes als JSON direkt auf CSS-Variablen abbilden.
3. **Ein WaveRT-Treiber mit dynamischen Endpunkten** (Struktur nach dem Microsoft-SysVAD-Beispiel, eigener Code).
4. **Eigener schlanker Updater statt Velopack** – wegen Maschinen-Installation (Treiber, ASIO, Dienst), versionierter Ordner mit automatischem Rollback und signierter Prüfsummen-Datei.
5. **Engine ist kein Session-0-Dienst**, sondern ein Hintergrundprozess in der Benutzersitzung (ASIO, Plugin-Fenster, Hotkeys, Gamepad und App-Sitzungen funktionieren in Session 0 nicht).
6. **Zusatzfunktionen sind Apps** (E9, Abschnitt 9, [apps.md](apps.md)): Sie liegen als signierte Pakete auf GitHub und werden im **App-Manager** per Knopf installiert, aktualisiert, eingestellt und entfernt. Der Grundumfang (Voicemeeter-Funktionen) ist eingebaut und nur schaltbar.

---

## 1. Ziele und Leitplanken

**Funktionsumfang:** 1:1 Voicemeeter Potato 3.x + VB-Cable, VB-Cable A+B, C+D, Hi-Fi Cable & ASIO Bridge, plus die Zusatzfunktionen aus Abschnitt 12 des Auftrags. Nachgebaut wird nur Verhalten – keine Namen, Grafiken, Texte oder Code von VB-Audio. VBAN wird nach der offenen Spezifikation kompatibel umgesetzt.

**Grundprinzip „alles einstellbar“:**
- Jeder Parameter hat Standardwert (= Voicemeeter), Standardbereich (= Voicemeeter), technische Grenze, Schrittweite, Feinschritt, Einheit. Der Expertenmodus erlaubt eigene Bereiche innerhalb der technischen Grenze.
- Anzahlen (Kanäle, Busse, Kabel, Streams, Knöpfe) sind Daten, keine Konstanten.
- Jede Funktion hat einen Schalter (global, pro Kanal/Bus, pro Szene). Ausgeschaltet = nicht im Echtzeit-Graph, kein Speicher, nicht in der Oberfläche.
- Einstellungen, die einen Neustart von Engine oder Treiber brauchen, sind im Datenmodell markiert (`restart = engine | driver | device`); die Engine startet dann selbst neu.

**Qualitätsziele (messbar):**

| Ziel | Messgröße |
|---|---|
| Stabil bei 128 Samples | 1 h Dauerlauf, 0 Aussetzer, 22 Kanäle, 8 Busse, alle Standardmodule an, Referenz-PC (4 Kerne, 2018+) |
| Keine Allokation im Echtzeitpfad | Debug-Build mit Allokations-Wächter; Linux-CI mit RealtimeSanitizer für den portablen Kern |
| Pegelanzeigen | 60 fps (bis 240 fps einstellbar), Peak-Hold, RMS, Clip-Speicher |
| Keine Zipper-Geräusche | jede kontinuierliche Größe geglättet (Standard 10 ms) |
| Update-Unterbrechung | Ton weg < 2 s, Mixer-Zustand identisch |
| Treiber | Driver Verifier ohne Befund, Sleep/Hibernate-Zyklen ohne BSOD, Deinstallation rückstandsfrei |

---

## 2. Systemübersicht

```mermaid
flowchart LR
  subgraph Apps["Windows-Apps (Spiel, Discord, Browser, DAW)"]
  end
  subgraph Kernel["Kernel: kwaudio.sys"]
    VIN["VAIO-Eingänge\n(Wiedergabegeräte)"]
    VOUT["VAIO-Ausgänge\n(Aufnahmegeräte)"]
    CAB["Kabel Cable/A/B/C/D …\n(Wiedergabe → Aufnahme, eigener SRC)"]
    HIFI["Hi-Fi-Kabel\n(bit-genau)"]
  end
  subgraph Engine["klangwerk-engine.exe (Benutzersitzung)"]
    GRAPH["Echtzeit-Graph\nStrips → Matrix → Busse → FX"]
    IO["Geräte-I/O\nWASAPI · KS · MME · DS · ASIO"]
    CTRL["Steuerung\nParameter · Szenen · Undo · Feature-Manager"]
    NET["VBAN · Web/WebSocket · MQTT"]
    TRAY["Tray-Symbol"]
  end
  HW["Audio-Hardware"]
  UI["klangwerk-ui.exe\n(WebView2)"]
  PHONE["Handy-Browser"]
  REM["klangwerk_remote.dll\nStream Deck, Touch Portal, Skripte"]
  ASIO["klangwerk_asio*.dll\nin der DAW"]
  HELP["klangwerk-helper\n(Dienst, SYSTEM)"]
  GH["GitHub Releases\nUpdates · App-Katalog · App-Pakete"]
  APPS["Apps aus dem App-Manager\nAudio-Module · Dienste · UI-Teile"]

  Apps -- Wiedergabe --> VIN
  VOUT -- Aufnahme --> Apps
  Apps <--> CAB
  Apps <--> HIFI
  VIN <-- "Ringpuffer (Shared Memory)" --> GRAPH
  VOUT <-- "Ringpuffer" --> GRAPH
  IO <--> HW
  GRAPH <--> IO
  UI <-- "Named Pipe + Shared Memory" --> CTRL
  PHONE <-- "WebSocket (PIN/Token)" --> NET
  REM <-- "Named Pipe" --> CTRL
  ASIO <-- "Shared Memory + Events" --> GRAPH
  CTRL -- "Treiber-/Update-Aufträge" --> HELP
  HELP -- "IOCTL / pnputil / SetupAPI" --> Kernel
  CTRL -- "Updates, App-Katalog, App-Pakete" --> GH
  APPS -- "Audio-Module (DLL im Graph)" --> GRAPH
  APPS -- "Dienste (eigene Prozesse)" --> CTRL
  APPS -- "UI-Teile (Einstellungen, Ansichten)" --> UI
```

**Warum fünf Teile statt einem Programm:**
- Der Ton darf nicht stehen, wenn die Oberfläche geschlossen, abgestürzt oder gerade aktualisiert wird → Engine und UI getrennt.
- Nur ein kleiner, streng prüfender Teil braucht Adminrechte (Helfer). Die Engine, die Plugins lädt und Netzwerkpakete (VBAN) verarbeitet, läuft bewusst **ohne** erhöhte Rechte.
- Der Treiber muss auch ohne laufende Engine funktionieren (Kabel sind eigenständig wie VB-Cable).

---

## 3. Prozesse im Detail

### 3.1 Engine (`klangwerk-engine.exe`)

- Start bei Anmeldung über eine Aufgabe der Aufgabenplanung („bei Anmeldung“, verzögerter Start einstellbar, Standard 5 s, Neustart bei Absturz). Der Tray-Eintrag gehört der Engine, damit er auch ohne UI da ist.
- **Kein Windows-Dienst in Session 0**, weil dort nicht funktionieren: viele ASIO-Treiber und deren Control-Panels, VST3-Editorfenster, globale Hotkeys und Low-Level-Tastaturereignisse, XInput-Gamepads, Tray, Pro-Benutzer-App-Sitzungen (Lautstärkemixer). Zusätzlich soll ein Prozess, der Plugins lädt und Netzwerkdaten parst, keine SYSTEM-Rechte haben.
- Genau eine Engine pro Benutzersitzung (benannter Mutex `Local\KlangWerk.Engine`).
- Absturzsicherung: Watchdog in der Aufgabenplanung + Zustandssicherung alle 2 s (nur bei Änderung) nach `%LOCALAPPDATA%\KlangWerk\state\autosave.json`.

### 3.2 Oberfläche (`klangwerk-ui.exe`)

- Win32-Fenster mit WebView2 (Evergreen-Laufzeit; unter Windows 11 vorhanden, unter Windows 10 installiert der Installer den Bootstrapper).
- Die UI ist ein Client der Engine wie jeder andere – sie hat keinen eigenen Audiozustand. Schließen der UI ändert nichts am Ton.
- Pegeldaten kommen nicht über Nachrichten, sondern über Shared Memory: Engine schreibt einen Meter-Block, der UI-Host kopiert ihn je Bild in einen WebView2-`SharedBuffer`, die UI liest ihn als `Float32Array` (kein JSON, keine Allokation pro Bild).
- Weitere Fenster (Macro-Buttons, Device-Checker, ASIO-Bridge, Recorder, MIDI-Mapping) sind Fenster desselben UI-Prozesses.

### 3.3 Helfer-Dienst (`klangwerk-helper.exe`, Dienstname `KlangWerkHelper`)

- Einmalig vom Installer eingerichtet, läuft als LocalSystem, Starttyp „Manuell (Trigger-Start)“ – er startet nur bei Bedarf und beendet sich nach 60 s Leerlauf.
- Named Pipe mit festem, kleinem Befehlssatz. Jeder Befehl prüft seine Eingaben selbst; es gibt keinen Befehl „führe X aus“ oder „schreibe Datei Y“.

| Befehl | Prüfung |
|---|---|
| `driver.install` / `driver.update` | Paket liegt im Installationsordner, Katalog-Signatur gültig, Herausgeber = KlangWerk-Zertifikat |
| `driver.restart_device` | nur Geräte mit KlangWerk-Hardware-ID |
| `endpoint.set_format` (Device-Checker) | nur KlangWerk-Endpunkte, Format aus erlaubter Liste |
| `update.apply` | minisign-Signatur des Manifests, SHA-256 jeder Datei, Authenticode der EXE/DLLs |
| `update.rollback`, `update.confirm_healthy`, `update.launch_choice` | nur Versionen, die im Installationsordner existieren |
| `asio.register` / `asio.unregister` | nur KlangWerk-DLLs aus dem aktiven Versionsordner |

### 3.4 Kerneltreiber (`kwaudio.sys`) und virtueller ASIO-Treiber

Siehe Abschnitt 6.

### 3.5 Starter (`KlangWerk.exe`)

Kleines Startprogramm im Installationsordner. Verknüpfungen und Autostart zeigen immer darauf. Es fragt (über den Helfer) ab, welche Version aktiv ist, startet `app-<version>\klangwerk-ui.exe` bzw. `…\klangwerk-engine.exe` und zählt Startversuche einer neuen Version mit (Grundlage für den automatischen Rollback, Abschnitt 11).

---

## 4. Tech-Stack-Entscheidungen

### E1 – Engine: C++20 ohne Audio-Framework

| | |
|---|---|
| **Entscheidung** | Eigene Engine in C++20 (MSVC unter Windows; Clang/GCC für den portablen Kern in der Linux-CI). |
| **Begründung** | Kern des Produkts ist ein Mehrgeräte-Mixer mit unabhängigen Takten, Drift-Ausgleich und eigenen virtuellen Geräten. Gängige Frameworks (JUCE, PortAudio, RtAudio) sind auf *ein* Gerät pro Stream ausgelegt; ihr I/O-Teil müsste ohnehin ersetzt werden. Echtzeitregeln (keine Allokation, keine Sperren) lassen sich nur durchsetzen, wenn wir den Pfad vollständig besitzen. |
| **Konsequenz** | Alle Backends (WASAPI, MME, DirectSound, KS, ASIO) selbst; Bibliotheken nur außerhalb des Echtzeitpfads oder als kleine, geprüfte Bausteine (Tabelle E8). |

Der **portable Kern** (`core/`: Datenmodell, DSP, Graph, VBAN, Skriptsprache, Update-Logik) enthält keinen Windows-Code und wird auch unter Linux gebaut und getestet. Das macht Tests schnell und ermöglicht Sanitizer, die es unter MSVC nicht gibt.

### E2 – Oberfläche: WebView2 + TypeScript + Svelte 5

Bewertet gegen die Anforderungen aus 0c, 10 und 12:

| Kriterium | WebView2 + TS/Svelte | Qt 6 (QML) | JUCE 8 | WinUI 3 | Dear ImGui |
|---|---|---|---|---|---|
| Eigene Pult-Optik, dicht, eigene Controls | ✔ Canvas/SVG/CSS | ✔ Scenegraph | ✔ | ~ Fluent-geprägt, eigenes Zeichnen über Win2D | ✔ |
| 60 fps Pegel, Spektrum | ✔ GPU-Compositing, Canvas/WebGL, SharedBuffer | ✔ | ✔ (Direct2D) | ✔ | ✔ |
| Barrierefreiheit (WCAG AA, Tastatur, Screenreader) | ✔ ARIA → UIA, automatische Prüfung mit axe-core | ~ eigene Items brauchen Handarbeit | ~ vorhanden, eigene Controls Handarbeit | ✔ | ✘ kein Screenreader |
| Skalierung 75–200 %, HiDPI | ✔ | ✔ | ✔ | ✔ | ~ |
| Themes als JSON (Farben, Schrift, Dichte, Radien) | ✔ 1:1 auf CSS-Variablen | ~ eigenes Theme-System | ~ eigenes System | ~ | ~ |
| **Handy-Fernsteuerung (Abschnitt 12)** | ✔ **dieselbe Codebasis** | ✘ zweite UI nötig | ✘ zweite UI | ✘ zweite UI | ✘ |
| Testbarkeit (CI, Screenshots, Linux-Entwicklung) | ✔ Playwright gegen Mock-Engine | ~ | ~ | ✘ nur Windows | ~ |
| Lizenz | ✔ frei | ~ LGPL (dynamisch linken) | ✘ AGPLv3 oder kostenpflichtig | ✔ | ✔ |
| Speicherbedarf bei offener UI | ✘ ca. 100–200 MB | ~ 60–100 MB | ✔ 30–50 MB | ~ | ✔ |

**Entscheidung:** WebView2 + TypeScript + Svelte 5 + Vite. Pegel, EQ-Kurven, Spektrum und Kabel-Ansicht als Canvas/WebGL außerhalb des Framework-Renderings. Eigene Controls, keine UI-Komponentenbibliothek. Schriften: IBM Plex Sans + IBM Plex Mono (OFL, mitgeliefert, keine Online-Abhängigkeit). Icons: Lucide (ISC).

**Begründung:** Das stärkste Argument ist die Handy-Fernsteuerung im WLAN: sie ist dieselbe UI mit anderem Layout, über den HTTP-Server der Engine ausgeliefert. Zweitens bilden JSON-Themes direkt auf CSS-Variablen ab. Drittens ist die UI ein reiner Client des dokumentierten Steuerprotokolls (Abschnitt 7) – sie bleibt austauschbar, falls sich WebView2 als falsche Wahl erweist.

**Gegenmaßnahmen zu den Schwächen:** Speicher – die UI darf geschlossen werden, die Engine bleibt schlank (Ziel < 60 MB). Startzeit – UI-Prozess bleibt nach dem Schließen optional 5 min im Tray vorgewärmt. „Web-Look“ – die Design-Regeln aus 0c gelten als harte Vorgaben, die Entwürfe in `docs/design/` werden vor dem Bau freigegeben.

### E3 – Treiber: ein WaveRT-Adapter mit dynamischen Endpunkten

| | |
|---|---|
| **Entscheidung** | Ein root-enumeriertes Gerät „KlangWerk Virtual Audio“ (`ROOT\KLANGWERKAUDIO`), PortCls-Adaptertreiber mit WaveRT-Miniports. Endpunkte (VAIO, Kabel, Hi-Fi) werden zur Laufzeit registriert und entfernt (Muster wie SysVAD für dynamische Endpunkte). Steuerung per IOCTL. |
| **Begründung** | WaveRT ist das Modell, das Windows 10/11 für niedrige Latenz erwartet (IAudioClient3, Paketmodus). Ein Adapter statt vieler Geräteknoten: Kabel ein- und ausschalten ohne Geräte-Installation, eine Treiberversion, ein Update-Pfad. |
| **Alternativen** | Ein Geräteknoten pro Kabel (SwDevice) – einfacher pro Gerät, aber jede Anzahländerung ist eine PnP-Installation mit Admin-Rechten. AVStream statt PortCls – mehr Freiheit, aber deutlich mehr eigener Code für dasselbe Ergebnis. |

### E4 – Updater: eigener schlanker Updater statt Velopack

| Anforderung aus 0d | Velopack | Eigener Updater |
|---|---|---|
| Versionsordner `app-x.y.z\`, alte Version bleibt bis zum erfolgreichen Start | ✘ ein `current`-Ordner | ✔ |
| Automatischer Rollback nach fehlgeschlagenem Start | ✘ nicht eingebaut | ✔ Startzähler im Helfer |
| Signierte Prüfsummen-Datei (eigener Schlüssel) zusätzlich zu Authenticode | ~ nur Hashes im Feed | ✔ minisign (Ed25519) |
| Delta = nur geänderte Dateien, von *jeder* Vorversion | ~ binäre Deltas zwischen Paketfolgen | ✔ Datei-Manifest |
| Maschinenweite Teile (Treiber, ASIO-DLL für alle DAWs, Dienst) | ✘ auf Per-User-Installation ausgelegt | ✔ über Helfer-Dienst |
| Engine als Dauerprozess + ASIO-DLL in fremden Prozessen | ~ Koordination ohnehin eigen | ✔ |
| Aufwand | gering | mittel (geschätzt 2 000 Zeilen C++ + Release-Skripte) |

**Entscheidung:** eigener Updater. Kryptografie und Download nutzen geprüfte Bausteine (Monocypher für Ed25519/BLAKE2b, WinVerifyTrust für Authenticode, WinHTTP für HTTPS). Details in Abschnitt 11.

### E5 – Erstinstallation: Inno Setup 6, Logik im Helfer

Der Installer kopiert Dateien, richtet den Helfer-Dienst ein und ruft dann `klangwerk-helper.exe --setup` auf. Treiber-Installation, Gerät anlegen, ASIO-Registrierung, Autostart-Aufgabe und Deinstallation liegen im Helfer (C++, testbar, auch von Updates nutzbar). Inno Setup ist auf den GitHub-Windows-Runnern verfügbar und für kommerzielle Nutzung frei.

### E6 – Kommunikation

| Strecke | Transport | Inhalt |
|---|---|---|
| UI ↔ Engine | Named Pipe `\\.\pipe\KlangWerk.<SID>.control` (ACL: nur der Benutzer, `PIPE_REJECT_REMOTE_CLIENTS`) | JSON-Nachrichten (Abschnitt 7.2) |
| Engine → UI (Pegel, Spektrum) | Shared Memory `Local\KlangWerk.Meters` | binärer Block, Seqlock |
| Remote-DLL ↔ Engine | dieselbe Named Pipe | dieselben Nachrichten |
| Handy/Browser ↔ Engine | HTTP + WebSocket (Standard aus; nur 127.0.0.1 oder LAN nach Freigabe) | dieselben Nachrichten, PIN-Kopplung, Token |
| DAW (ASIO) ↔ Engine | Shared Memory + Ereignispaare | Audio-Blöcke |
| Engine ↔ Treiber | IOCTL + gemappter Ringpuffer + „Clock-Page“ | Audio, Takt, Steuerung |
| Engine ↔ Helfer | Named Pipe `\\.\pipe\KlangWerk.Helper` | feste Befehle (3.3) |

### E7 – Build und Werkzeuge

- CMake ≥ 3.28 für alles außer Treiber; Treiber über MSBuild mit WDK (in CI als NuGet-Paket `Microsoft.Windows.WDK.x64`).
- UI: Node 22 LTS, Vite, Svelte 5, TypeScript 5.
- Generatoren: Python ≥ 3.11 (nur Standardbibliothek: `tomllib`).
- CI/Release: GitHub Actions (Windows- und Linux-Runner), Changelog mit git-cliff aus Conventional Commits.
- Versionierung: SemVer. App-Version aus dem Git-Tag, Treiber mit eigener Version (`version.json`).

### E8 – Drittbibliotheken

Nur freizügige Lizenzen; nichts davon im Echtzeitpfad außer, wo vermerkt.

| Baustein | Bibliothek | Lizenz | Wo |
|---|---|---|---|
| JSON (Steuerung, Profile) | nlohmann/json | MIT | Steuerpfad |
| Signaturprüfung | Monocypher (Ed25519, BLAKE2b) | BSD-2 / CC0 | Updater |
| Tests | doctest | MIT | Tests |
| FFT (Spektrum, HRTF-Faltung) | PFFFT | BSD-artig | Analyse/Engine-Worker; Faltung im RT-Pfad vorallokiert |
| Datei-Lesen (Player) | dr_wav / dr_flac / dr_mp3 | Public Domain / MIT-0 | Worker |
| FLAC schreiben | libFLAC | BSD-3 | Recorder-Thread |
| MP3 schreiben | LAME (als DLL) | LGPL | Recorder-Thread |
| KI-Rauschfilter | RNNoise (Standard), DeepFilterNet über ONNX Runtime (optional) | BSD-3 / MIT, Apache-2 | Strip-Modul (eigener Worker-Thread mit fester Latenz) |
| HRTF-Dateien | libmysofa | BSD-3 | Laden außerhalb RT |
| Update-Pakete | zstd | BSD | Updater |
| App-Pakete (.kwapp = ZIP) lesen | miniz | MIT | AppHost (nicht Echtzeit) |
| HTTP/WebSocket-Server | civetweb | MIT | Fernsteuerung |
| VST3-Hosting | Steinberg VST3 SDK | MIT (ab 3.8) | Plugin-Host (Lizenz bei Einbindung erneut prüfen) |
| ASIO | Steinberg ASIO SDK | Steinberg-Lizenz oder GPLv3 | nur Header, **nicht im Repo**; CI lädt es aus einem Secret-geschützten Speicher |
| WebView2 | Microsoft.Web.WebView2 SDK | Microsoft-Lizenz (Loader weitergebbar) | UI |

Resampler, Biquads, Kompressor, Gate, Reverb, Delay, Bus-Modi, VBAN, Skriptsprache, SHA-256 und SemVer sind eigener Code (volle Kontrolle über Echtzeitverhalten, testbar gegen Referenzwerte).

### E9 – Zusatzfunktionen als Apps (App-Manager)

| | |
|---|---|
| **Entscheidung** | Der Feature-Manager wird zum **App-Manager**. Eingebaut bleibt der Grundumfang: Voicemeeter-Funktionen, Treiber, Kanäle und Gruppen, Updates, Geräte-Wiedererkennung, Undo, Diagnose. Zusatzfunktionen – alles aus Abschnitt 12 des Auftrags und eigenständige Werkzeuge wie Macro-Buttons, Device-Checker und ASIO-Bridge – sind **Apps**: signierte Pakete auf GitHub, im App-Manager per „Installieren“ geladen, dort eingestellt, aktualisiert und entfernt. |
| **Begründung** | Wunsch des Auftraggebers. Dazu: kleinere Grundinstallation, eigene Versionen und Updates je Zusatzfunktion ohne neue KlangWerk-Version, und nicht installierte Funktionen kosten nachweislich nichts. |
| **Aufbau** | Eine App besteht aus einem oder mehreren Teilen: Audio-Modul (DLL mit stabiler C-Schnittstelle, läuft im Echtzeit-Graph), Dienst (eigener Prozess, spricht das Steuerprotokoll), UI-Teil (Web-Bundle für Einstellungen und Ansichten), Parameter- und Schalterdefinitionen im Format des Datenmodells, Assets (KI-Modelle, HRTF-Dateien). |
| **Konsequenz** | Ab Phase 2 gibt es eine stabile Modul-Schnittstelle (ABI-Version) und eine versionierte Steuerprotokoll-Version. Katalog und Pakete werden wie KlangWerk-Updates mit minisign signiert. Details: [apps.md](apps.md). |

---

## 5. Audio-Engine

### 5.1 Threads und Echtzeitregeln

| Thread | Priorität | Aufgabe |
|---|---|---|
| Mix-Thread | MMCSS „Pro Audio“, `AVRT_PRIORITY_CRITICAL` | ein Zyklus = Eingänge holen → Graph rechnen → Ausgänge schreiben |
| Geräte-Threads (je Gerät mit eigenem Takt) | MMCSS „Pro Audio“ | WASAPI-Events, MME-/DS-Puffer, KS-Notifications; füllen/leeren Ringpuffer |
| ASIO-Callback | vom ASIO-Treiber | bei ASIO als Master: ist zugleich der Mix-Zyklus |
| Steuer-Thread | normal | Pipe, Parameter, Szenen, Undo, Feature-Manager, Graph-Neubau |
| Worker-Pool | unter normal | Recorder-Schreiben, Spektrum/FFT, Meter-Aufbereitung, Datei-Dekodierung, KI-Rauschfilter |
| Netzwerk | über normal | VBAN senden/empfangen (eigener Jitter-Puffer) |

Regeln für alles, was im Mix- oder Geräte-Thread läuft:
- keine Allokation, kein `new`/`delete`, keine Sperren, kein I/O, keine Systemaufrufe außer den Audio-APIs selbst;
- Kommunikation nur über lock-freie SPSC-Warteschlangen (Steuerung → RT), Seqlock/Tripelpuffer (RT → Steuerung) und atomaren Zeigertausch (Graph);
- FTZ/DAZ gesetzt (Denormale); SSE2 als Basis, AVX2 per Laufzeitwahl;
- Debug-Builds ersetzen `operator new` im RT-Thread durch einen Wächter, der sofort abbricht.

### 5.2 Takt, Master, Drift-Ausgleich, Resampling

- **Master-Takt:** standardmäßig das Gerät auf A1 (wie Voicemeeter). Die Haupt-Samplerate kommt von A1 oder wird erzwungen (`engine.sr_source`, `engine.sr_preferred`).
- **Alle anderen Geräte** haben einen Ringpuffer und einen **adaptiven Resampler**: Nennverhältnis (z. B. 44 100 → 48 000) × Driftfaktor. Der Driftfaktor wird von einem PI-Regler auf den Füllstand des Ringpuffers gestellt (Ziel: halber Puffer, Korrektur typischerweise < ±200 ppm). Qualität pro Gerät wählbar: schnell (kubisch), gut (Polyphase 32 Taps), sehr gut (Polyphase 64 Taps), aus (nur bei gleicher Rate und gleichem Takt – sonst Warnung).
- **Bit-genaue Wege:** VAIO-Geräte werden vom Engine-Takt gesteuert (5.6, 6.2), brauchen also keinen Resampler. Option „Samplerate folgen“ (Zusatzfunktion) schaltet ein Ausgabegerät auf die Rate der Quelle um, statt zu resampeln, und zeigt die echte Kette Quelle → Engine → Gerät an.
- **Swift-Modus:** die Engine rechnet in Teilblöcken (½ oder ¼ des A1-Puffers) mit eigenem hochauflösendem Timer (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`). Virtuelle Geräte und Eingänge mit kleinen Puffern werden dadurch öfter bedient – geringere Latenz auf virtuellen Wegen, höhere CPU-Last. *Annahme:* Das genaue Verfahren von Voicemeeter ist nicht veröffentlicht; nachgebaut wird das sichtbare Verhalten (siehe abweichungen.md).
- **Gerät fällt weg:** Ringpuffer wird mit Stille gefüllt, Gerät als „fehlt“ markiert, Ersatzgerät (falls gesetzt) übernimmt. Fällt der Master weg, übernimmt ein interner Timer-Takt, bis A1 wieder da ist; mit `engine.auto_restart` startet die Engine danach selbst neu.

### 5.3 Signalgraph

Der Mixer ist ein gerichteter, kreisfreier Graph aus Knoten: Quellen (Geräteeingang, VAIO-Ring, App-Mitschnitt, Loopback, VBAN-Eingang, Player, Bus-Rückführung, Quellen aus App-Modulen wie dem Soundboard), Strips, Busse, Effekt-Busse (Reverb, Delay/Multiband, FX1/FX2), Senken (Geräteausgang, VAIO-Ring, VBAN-Ausgang, Recorder, Direct Out, ASIO-Client).

- Der Steuer-Thread übersetzt das Modell in ein flaches **Render-Programm** (topologisch sortierte Liste von Operationen mit vorab reservierten Puffern).
- Der Mix-Thread führt das Programm aus. Änderungen der Struktur (Kanal anlegen/löschen, Modul an/aus, Routing) erzeugen ein neues Programm, das am Zyklusbeginn per atomarem Zeigertausch übernommen wird. Das alte wird im Worker freigegeben, sobald der Mix-Thread es nachweislich nicht mehr benutzt (Epochenzähler). → **Kanäle im Betrieb hinzufügen, ohne Engine-Neustart.**
- Wird ein Modul ein- oder ausgeschaltet, laufen alter und neuer Zustand während der Überblendzeit (Standard 10 ms) parallel und werden gekreuzt; danach verschwindet das ausgeschaltete Modul ganz aus dem Programm (keine CPU, kein Speicher).
- **Rückkopplungsschutz:** Bus-Rückführungen werden vor dem Tausch auf Zyklen geprüft. Ein Zyklus wird abgelehnt und in der UI erklärt („Bus B2 speist Kanal 9, der auf B2 geht“). Optional für Experten: Zyklus mit genau einem Block Verzögerung.
- **CPU pro Kanal:** jeder Knoten misst seine Rechenzeit (TSC, gemittelt), angezeigt pro Kanal.

### 5.4 Signalfluss

**Eingangskanal (Strip), Standardreihenfolge:**

```
Eingang → Trim/Phase → [Insert pre] → Gate → Kompressor → Denoiser → KI-Rauschfilter
→ De-Esser/Expander/Exciter/Sättigung (Zusatz) → Intellipan (Farbe | Position/3D | Modulation)
→ Voice-Modeler → 3-Band-EQ (virtuell) → Karaoke (virtuell) → 6-Band-EQ → [Insert post]
→ Pre-Fader-Abgriffe (Recorder, Direct Out „pre“, FX-Sends „pre“)
→ Fader/Mute/Solo → Limiter (gelb | grün 5 ms Lookahead) → Ducking → Lautheits-Normalisierung
→ Post-Fader-Abgriffe → Matrix: pro Bus eigener Pegel (Gain-Layer), Pre/Post wählbar → Busse
```

M.C (Center stumm), Mono und 5.1-Panner sitzen am Matrix-Eingang. Die Reihenfolge der Dynamik-/Klangmodule ist im Expertenmodus änderbar.

**Bus (Ausgang):**

```
Summe (32 bit, optional 64 bit) + FX-Returns → Bus-Modus-Matrix (14 Modi) → Master-EQ (pro Kanal 6 Zellen,
Trim, Delay) → Gain/Mute → Limiter → Peak-Remover → Crossfeed/HRTF/AutoEQ (Zusatz) → Mono/Tausch
→ Output-Delay → Ausgabegerät (Resampler falls nötig) / VAIO-Ring / VBAN / Recorder
```

**Effekte:** Reverb und Delay (bzw. Multiband-Kompressor statt Delay) sind eigene Busse mit Send von jedem Strip (0 … 10, pre/post) und Return in jeden Bus (0 … 10). FX1/FX2 schicken über beliebige Gerätekanäle (ASIO, WASAPI, KS) zu externen Geräten und holen das Ergebnis zurück.

### 5.5 Parameter im Echtzeitpfad

- Kontinuierliche Parameter (Pegel, Pan, Sends, EQ) werden im Modul geglättet: Pegel per Sample-Rampe, Filter per Koeffizienten-Interpolation pro Teilblock (32 Samples), sprunghafte Typwechsel per Überblendung.
- Diskrete Parameter (Mute, Routing, Modus) mit kurzer Überblendung (Standard 10 ms), damit nichts knackt.
- Jeder Parameter trägt im Datenmodell seine Glättungszeit (`smooth`); Standard 10 ms.

### 5.6 Geräte-Backends

| API | Modus | Takt | Hinweise |
|---|---|---|---|
| WASAPI shared | Event-gesteuert, `IAudioClient3` für kleine Perioden, wo der Treiber es erlaubt | Gerät | Windows-Mixer dazwischen; Formatwandlung selbst |
| WASAPI exclusive | Event-gesteuert, periodenausgerichtet | Gerät | Format-Aushandlung 32f/32/24/16, Kanalmasken |
| MME | `waveIn`/`waveOut`, n Puffer | Gerät (grob) | Kompatibilität; Standardpuffer 1024 |
| DirectSound | Notification-Positionen | Gerät (grob) | Zusatz gegenüber dem Original |
| Kernel Streaming | direkt per `KsCreatePin`; WaveRT-Pins (Positionsregister, Notification) und klassische Pins | Gerät | geringste Latenz ohne ASIO; gerätespezifisch, deshalb nach WASAPI/ASIO |
| ASIO | Steinberg-Host-Schnittstelle | ASIO-Treiber | ein ASIO-Treiber pro Prozess (ASIO-Grenze); SR-Modus „Treiber“/„erzwingen“ |
| VAIO (eigene) | Ringpuffer im Shared Memory | **Engine** | Engine schreibt ihren Takt in eine Clock-Page; der Treiber leitet daraus die Position ab → kein Drift, kein Resampler |
| App-Kanal | Process-Loopback (`AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK`) | Windows-Engine | laut Doku ab Build 20348 (Windows 11); unter Windows 10 Rückfall auf App-Routing |
| Loopback-Kanal | WASAPI-Loopback auf beliebigem Wiedergabegerät | Gerät | |

Pro Gerät überschreibbar: Samplerate, Puffer, Kanalzahl, Kanalauswahl, Resampler-Qualität, Ersatzgerät.

**App-Routing im Mixer (Zusatz):** Zuweisung „App → Kanal“ setzt das Standardgerät pro App. Windows bietet dafür keine dokumentierte Schnittstelle; genutzt wird die versionsabhängige, undokumentierte Audio-Policy-Schnittstelle, die auch bekannte Werkzeuge verwenden. Deshalb: hinter eigenem Schalter, Version-Erkennung, Rückfall auf Process-Loopback + Stummschalten der App-Sitzung am Originalgerät.

### 5.7 Geräte wiedererkennen

Gespeichert wird ein Fingerabdruck: API, Endpunkt-ID, Name, Adaptername, Instanz-ID (bei USB inkl. VID/PID, Seriennummer, Container-ID). Beim Start und bei jedem Geräteereignis wird bewertet (exakte ID > gleiche Hardware an anderem Port > gleicher Name). Treffer über der Schwelle werden still verbunden, unsichere Treffer in der Statusleiste zur Bestätigung angeboten.

### 5.8 Pegelanzeigen und Analyse

- Engine misst pro Kanal Peak (seit letztem Lesen), RMS (300 ms), Clip (bleibt stehen bis Reset), optional True-Peak (4-fach überabgetastet) und LUFS (EBU R128: Momentary, Short-term, Integrated).
- Peak-Hold, Abfall und Skala rechnet die UI (rein visuell, einstellbar).
- Spektrum/Spektrogramm/Korrelation: Abgriff im RT-Thread in einen Ring, FFT im Worker, nur für Kanäle, deren Ansicht offen ist.

### 5.9 Diagnose

Jeder Aussetzer erzeugt einen Eintrag mit Zeitstempel (QPC + Uhrzeit), Gerät, Ursache (Ring leer, Ring voll, Zyklus zu spät, Drift-Regler am Anschlag, Gerät verloren, Treiber-DMA-Fehler) und Kontext (Puffer, CPU des Zyklus). Hohe DPC-Latenz wird indirekt erkannt (Weckverspätung des Mix-Threads); eine echte DPC-Messung per ETW ist mit Adminrechten über den Helfer optional. Export als JSON Lines und CSV.

### 5.10 Leistungsbudget (Richtwert, 48 kHz, 128 Samples = 2,67 ms)

Ziel: Zyklus ≤ 35 % des Budgets bei Standard-Layout mit allen Standardmodulen → ca. 0,9 ms. Biquads als SoA über Kanäle vektorisiert, Summierung vektorisiert, Reverb/Delay je einmal pro Effekt-Bus statt pro Kanal.

---

## 6. Virtuelle Geräte

### 6.1 Aufbau von `kwaudio.sys`

- Ein root-enumeriertes Gerät, INF-Klasse `MEDIA`, PortCls-Adaptertreiber, WaveRT-Miniports, eigene Topologie-Miniports.
- **Endpunkt-Typen:**
  - **VAIO-Eingang:** Wiedergabegerät für Apps → Ring → Engine (Strip).
  - **VAIO-Ausgang:** Engine (Bus) → Ring → Aufnahmegerät für Apps.
  - **Kabel:** Wiedergabe-Pins „Speaker“ (bis 8 Kanäle) und „Line“ (bis 16 Kanäle) → Kernel-Ring mit SRC → Aufnahme-Pin. Läuft ohne Engine.
  - **Hi-Fi-Kabel:** wie Kabel, aber ohne SRC; Ein- und Ausgang müssen dieselbe Rate haben, sonst wird der zweite Stream abgelehnt und das Kontrollfenster meldet den Mismatch.
- Konfiguration liegt im Software-Schlüssel des Geräts (`Endpoints\NN`: Typ, Name, Icon, Kanäle, Formate, Max-Latenz, Lautstärke-Verhalten, Loopback). Beim Start werden alle aktiven Endpunkte registriert; zur Laufzeit legt ein IOCTL Endpunkte an oder entfernt sie. Abgeschaltete Endpunkte verschwinden aus der Windows-Geräteliste.
- Endpunkt-IDs bleiben stabil, solange Referenzname und Pin gleich bleiben – Windows-Zuordnungen der Apps überleben Aus/An und Treiber-Updates.

### 6.2 Datenpfad

- Pro Stream ein zyklischer WaveRT-Puffer (Paketmodus für `IAudioClient3`), Position und Notification aus einem hochauflösenden Kernel-Timer (`ExAllocateTimer` mit `EX_TIMER_HIGH_RESOLUTION`, 1 ms).
- Im Timer-DPC wird zwischen WaveRT-Puffer und Endpunkt-Ring kopiert (wenige kB je ms).
- **Endpunkt-Ring ↔ Engine:** nicht ausgelagerter Speicher, per MDL in den Engine-Prozess eingeblendet (beim IOCTL im Kontext der Engine; Ausblenden in `IRP_MJ_CLEANUP` der Engine-Handle). Kopf mit 64-bit-Schreib-/Lesezählern, Format, Sequenz.
- **Clock-Page:** die Engine schreibt je Zyklus ihren Samplezähler und QPC-Zeitstempel; der Treiber berechnet daraus die Position der VAIO-Endpunkte → VAIO läuft exakt im Engine-Takt. Ohne Engine (oder wenn die Clock-Page veraltet ist) läuft der Endpunkt mit eigenem Timer weiter und liefert Stille bzw. verwirft Daten, damit keine App hängen bleibt.
- **Steuerweg:** eigenes Steuer-Geräteobjekt neben PortCls (Dispatch-Weiterleitung) mit Geräteschnittstelle; Alternative: eigener KS-Property-Satz am Filter. Entscheidung nach Prototyp in Phase 3.
- Gleitkomma im Kernel nur SSE2 (x64); AVX nur innerhalb `KeSaveExtendedProcessorState`. Der Kabel-SRC ist ein Polyphasen-Filter mit Festkomma-Koeffizienten (bit-stabil, keine FPU-Zustandsfragen).

### 6.3 Kabel: Samplerate und Max-Latenz

- Interne Rate (Standard 48 kHz, Liste 44,1 … 192 kHz + Freiwert); Ein- und Ausgang dürfen andere Raten haben → SRC im Kernel mit Qualität schnell / gut / sehr gut / aus (bit-genau, dann nur bei gleicher Rate).
- Max-Latenz = Größe des internen Rings in Samples (Standard 7168), skaliert mit interner Rate ÷ I/O-Rate. Regel: Max-Latenz ≥ 3 × größter Client-Puffer. Bei Verstoß: rote Warnung mit Vorschlagswert.
- Statistik pro Kabel: Verteilung der Client-Puffergrößen (b128 … b2048, beim Hi-Fi-Kabel bis 2048), DMA-Fehlerzähler (Ring über-/unterlaufen), aktuelle Formate.

### 6.4 IOCTL-Satz (Entwurf)

| Code | Zweck |
|---|---|
| `GET_VERSION` | Treiberversion, Protokollversion (Abgleich mit App, Abschnitt 11.4) |
| `LIST_ENDPOINTS` / `ADD_ENDPOINT` / `REMOVE_ENDPOINT` / `CONFIGURE_ENDPOINT` | Endpunkte verwalten |
| `MAP_RING` / `UNMAP_RING` | Ring in die Engine einblenden |
| `MAP_CLOCK_PAGE` | Clock-Page einblenden |
| `GET_STATS` / `RESET_STATS` | Pufferstatistik, DMA-Fehler, Pegel (für Kontrollfenster der Kabel) |
| `SET_CABLE_PARAMS` | interne Rate, Max-Latenz, SRC-Qualität, Lautstärke-Verhalten |

### 6.5 Namen, Icons, Formate, Lautstärke, Loopback

- Namen und Icons kommen aus dem Endpunkt-Konfigurationsschlüssel; „Pin-Name/Icon zurücksetzen“ setzt auf den Standard zurück und registriert den Endpunkt neu.
- Formate: 16/24-bit PCM und 32-bit Float, Kanäle und Raten laut Konfiguration. Der Device-Checker kann das Windows-Standardformat eines Endpunkts setzen (über den Helfer, Adminrechte).
- **Windows-Lautstärkeregelung aus (Standard):** der Endpunkt meldet einen Lautstärke-Knoten, wendet ihn aber nicht an → Signal bleibt bit-genau. **An:** der Treiber wendet die Lautstärke an.
- **Loopback (Standard an):** *Annahme* – siehe abweichungen.md. Umgesetzt wird: läuft die Engine nicht, verbindet der Treiber VAIO-Eingang und VAIO-Ausgang desselben Paares direkt (wie ein Kabel), damit Apps weiterlaufen und Ton durchkommt.

### 6.6 Signierung und Installation

- **Entwicklung:** Testsigning (`bcdedit /set testsigning on`, Secure Boot aus), Testzertifikat im Store „Vertrauenswürdige Herausgeber“.
- **Release:** EV-Codesignaturzertifikat (für das Partner-Center-Konto) + **Attestation Signing** über das Microsoft Hardware Dev Center. Damit lädt der Treiber auf Windows 10/11 Desktop mit Secure Boot. Die CI erzeugt das CAB, die Einreichung ist zunächst manuell, später über die Partner-Center-API.
- **Installation (Helfer):** Treiberpaket in den Driver Store (`DiInstallDriver`), Root-Gerät anlegen (SetupAPI: `SetupDiCreateDeviceInfo` + `DIF_REGISTERDEVICE`), Treiber binden (`UpdateDriverForPlugAndPlayDevices`).
- **Update ohne Neuinstallation:** neues Paket per `pnputil /add-driver … /install` bzw. `UpdateDriverForPlugAndPlayDevices` auf denselben Geräteknoten → Geräte-ID, Endpunkt-IDs und App-Zuordnungen bleiben. Neustart nur, wenn Windows ihn meldet (`RebootRequired`); bis dahin läuft der alte Treiber.
- DIFx ist von Microsoft abgekündigt und wird nicht verwendet.
- **Deinstallation:** Gerät entfernen, Paket aus dem Driver Store löschen (`pnputil /delete-driver … /uninstall`), Konfigurationsschlüssel und MMDevice-Reste prüfen.

### 6.7 Tests des Treibers

Driver Verifier (Standardregeln + DDI-Konformität), CodeQL-Treiberregeln, InfVerif, ApiValidator; HLK-Auszug (DevFund: PnP, Sleep/Hibernate mit pwrtest, Surprise Removal); eigener Belastungstest: 1 000 × Endpunkt an/aus, 24 h Kabel-Dauerlauf mit wechselnden Raten, Messung von Drift und DMA-Fehlern; rückstandsfreie Deinstallation (Registry- und Driver-Store-Vergleich vorher/nachher).

### 6.8 Virtueller ASIO-Treiber

- COM-In-Proc-Server mit IASIO-Schnittstelle, 64- und 32-bit. Registrierung unter `HKLM\SOFTWARE\ASIO` (über Helfer).
- Instanzen: je VAIO-Gerät ein ASIO-Zugang (Standard bis 4 Clients gleichzeitig, frei), plus „KlangWerk Insert“ für den Patch-Insert.
- Takt kommt von der Engine: die Engine signalisiert pro Block ein Ereignis, ein Thread in der DAW ruft `bufferSwitch` auf. Ausbleibende Antwort der DAW → Engine überbrückt (Bypass) und zählt den Fehler.
- Die DLL liegt im Versionsordner; bei Updates wird die Registrierung auf den neuen Ordner umgestellt. Laufende DAWs behalten die alte DLL – deshalb ist das Shared-Memory-Protokoll versioniert und die Engine spricht mindestens die Vorversion.

### 6.9 ASIO-Bridge und Device-Checker

- **ASIO-Bridge** ist eine App mit eigenem Prozess (mit KlangWerk vorinstalliert): Hi-Fi-Kabel → ASIO-Gerät. Eigener Prozess, weil ein Prozess praktisch nur einen ASIO-Treiber gleichzeitig laden kann und die Engine ihren für A1 braucht. Die Bridge blendet den Kabel-Ring direkt ein. „Pass Through“ (Standard): Zwischenpuffer, robust. „ASIO Direct“: der ASIO-Callback liest direkt aus dem Kabel-Ring, geringste Latenz, setzt gleiche Rate voraus. Die Rate des Kabeleingangs wird automatisch auf das ASIO-Gerät übertragen. Warnungen wie im Auftrag (Rate-Mismatch blinkend, ASIO-Puffer > ⅓ Max-Latenz, falscher ASIO-Takt mit gemessener Rate in Rot, „GESTOPPT“ mit Neustart-Knopf).
- **Device-Checker** (App, mit KlangWerk vorinstalliert) listet alle KlangWerk-Endpunkte mit Treiberzustand, Format (Rate, Bit, Kanäle) und erlaubt Formatänderung über den Helfer.

---

## 7. Steuerung und Protokolle

### 7.1 Adressierung und Skriptsprache

Jeder Parameter hat einen kanonischen Pfad: `strip[0].gain`, `bus[2].eq.ch[1].cell[3].freq`, `vban.out[0].port`. Zusätzlich gelten Voicemeeter-kompatible Namen (aus dem Datenmodell, Feld `vm`), Groß-/Kleinschreibung egal, Index in `[]` oder `()`:

```
Strip(0).Gain = -6;          Strip[0].Gain = -6;          strip[0].gain = -6
Bus(2).Mute = 1;             Strip[1].A1 = 1;             Bus[0].EQ.channel[1].cell[3].f = 1000
Strip[0].Gain += 3;          Strip[0].Gain -= 1.5;
Strip[0].FadeTo = (-20, 2000);    Strip[0].FadeBy = (6, 500);     Wait(250);
Command.Restart = 1;  Command.Load = "C:\…\Profil.json";  Command.Save = …;  Command.Reset = 1;
Command.Lock = 1;  Command.Show = 1;  Command.Shutdown = 1;
Feature("net.vban") = 0;     Scene("Gaming").Recall = 1;
Soundboard.Pad(3).Play = 1;  Soundboard.StopAll = 1;       (Befehle installierter Apps)
```

Derselbe Parser bedient Remote-DLL, VBAN-Text, Macro-Buttons, MIDI-Aktionen, Hotkeys und die Kommandozeile. Fade-Zeiten 0 … 120 000 ms.

### 7.2 Steuerprotokoll (Named Pipe / WebSocket)

Nachrichten sind JSON-Objekte mit Längenpräfix (Pipe) bzw. Textframes (WebSocket):

```jsonc
{"op":"hello","client":"ui","protocol":1}
{"op":"set","path":"strip[0].gain","value":-6.0,"gesture":"g42"}   // gesture = Undo-Gruppe
{"op":"script","text":"Strip(0).Gain = -6; Bus(2).Mute = 1;"}
{"op":"get","paths":["strip[*].gain"]}
{"op":"subscribe","paths":["strip[*]","bus[*].mute"],"maxRateHz":60}
{"op":"struct","action":"add_strip","template":"mikro","type":"hardware"}
{"ev":"changed","path":"strip[0].gain","value":-6.0,"source":"midi"}
{"ev":"dropout","device":"A1","cause":"ring_empty","t":"2026-12-05T20:14:03.112Z"}
```

Antworten tragen die Anfrage-ID. Änderungen werden gesammelt und höchstens mit der abonnierten Rate verschickt.

### 7.3 Remote-DLL und Audio-Callback-API

- `klangwerk_remote64.dll` / `…32.dll` mit C-ABI: Anmelden/Abmelden, Werte lesen/setzen (Zahl/Text), Skript ausführen, „geändert?“-Abfrage und Änderungs-Callback, Pegel lesen, Version.
- **Audio-Callback** an drei Punkten (Eingänge nach Trim, Bus-Eingang vor Bus-DSP, Bus-Ausgang vor Gerät): Shared Memory + Ereignispaar pro Client; die Engine wartet höchstens einen einstellbaren Bruchteil des Zyklus, sonst Durchreichen und Fehlerzähler.
- Bewusst **kein** Nachbau der Voicemeeter-Remote-DLL unter deren Namen (Auftrag: keine VB-Audio-Namen). Stream Deck und Touch Portal bekommen eigene Plugins über WebSocket (Phase 6).

### 7.4 Web-Fernsteuerung und MQTT

- HTTP-Server der Engine liefert die UI im Handy-Layout aus; WebSocket unter `/ws`.
- Standard: aus. Eingeschaltet zunächst nur `127.0.0.1`; LAN muss ausdrücklich freigegeben werden.
- Kopplung: 6-stellige PIN in der Desktop-UI → Token für das Gerät (widerrufbar), Begrenzung der PIN-Versuche, Prüfung des `Origin`-Headers (schützt gegen fremde Webseiten, die `ws://127.0.0.1` ansprechen), optional TLS mit selbstsigniertem Zertifikat.
- MQTT: Zustand und Befehle unter `klangwerk/<rechner>/…`, Home-Assistant-Discovery optional.

### 7.5 VBAN

Kompatibel zur offenen VBAN-Spezifikation:
- 28-Byte-Kopf: `'VBAN'`, `format_SR` (5 Bit Ratenindex + 3 Bit Unterprotokoll), `format_nbs` (Samples − 1, max. 256), `format_nbc` (Kanäle − 1), `format_bit` (Datentyp + Codec), Streamname (16 Byte), Framezähler (32 Bit). Nutzdaten ≤ 1 436 Byte.
- Raten nur aus der VBAN-Tabelle (21 Werte von 6 000 bis 705 600 Hz) – ein beliebiger Freiwert ist im Protokoll nicht darstellbar (siehe abweichungen.md).
- Unterprotokolle: Audio, Serial (inkl. MIDI), Text (Fernsteuerbefehle → Skriptparser, nur von freigegebenen IP-Adressen und Streamnamen), Video *(Format laut Spezifikation in Phase 5 prüfen)*.
- Eingang: Jitter-Puffer (Netzqualität 0 … 4 bestimmt die Tiefe) + adaptiver Resampler gegen Netzwerk-Drift. Format wird gelesen und angezeigt.

### 7.6 MIDI, Macro-Buttons, Eingabegeräte

- MIDI über WinMM (überall verfügbar), optional Windows MIDI Services. Learn-Modus, PTT, Feedback einfach/doppelt mit frei wählbaren Werten (Standard 127/0), Map als JSON (Import der Voicemeeter-MIDI-Map als XML vorgesehen).
- Macro-Buttons: eigenes Fenster der UI, Auslöse-Logik in der Engine (Tastatur-Hotkeys, Maus, XInput bis 4, MIDI, HID, Audio-Trigger mit Schwelle + Haltezeit). Aktionen: Skripte, Tastendrücke senden, Programme starten, MIDI an 2 Geräte, VBAN-Text/-MIDI, DMX512 über seriell (Enttec-Pro-Protokoll bzw. Open-DMX).
- Windows-Lautstärketasten können an einen wählbaren Bus gekoppelt werden.

### 7.7 Sicherheit (Übersicht)

| Angriffsfläche | Maßnahme |
|---|---|
| Fremde Webseite spricht `ws://127.0.0.1` an | Token-Pflicht, Origin-Prüfung, Standard aus |
| LAN-Fernsteuerung | PIN-Kopplung, Token pro Gerät, Versuchsbegrenzung, optional TLS |
| VBAN-Text als Fernsteuerung | Standard aus, IP-Liste, Streamname |
| Helfer-Dienst (SYSTEM) | fester Befehlssatz, Signaturprüfung, keine freien Pfade/Befehle, Pipe-ACL |
| Update-Pakete | minisign-Signatur (eigener Schlüssel) + SHA-256 + Authenticode-Herausgeber |
| Treiber-IOCTLs | Längen/Indizes geprüft, Fuzzing in Phase 3, Driver Verifier |
| Plugins (VST3) | im Engine-Prozess; Sandbox-Prozess als spätere Option |

---

## 8. Datenmodell (Überblick)

Details in [datenmodell.md](datenmodell.md), vollständige Tabelle in [parameter-referenz.md](parameter-referenz.md).

- **Quelle der Wahrheit:** `model/parameters.toml` und `model/features.toml`.
- **Generator** `model/generate.py` prüft (Standard im Bereich, Bereich innerhalb der Grenze, Schritt > 0, Enum-Standard vorhanden, Funktions-IDs existieren, keine Abhängigkeitskreise) und erzeugt:
  - C++-Tabellen für Engine und Werkzeuge,
  - `params.json` / `features.json` für die UI (Experten-Ansicht wird daraus automatisch aufgebaut),
  - die Referenzdokumente.
- **Profil** = JSON mit Formatversion; enthält Funktionsschalter, Layout (Kanäle/Busse mit stabilen IDs), Parameterwerte, Gruppen, Szenen, Bereichs-Overrides des Expertenmodus, MIDI-Maps, Macro-Layouts, Geräte-Fingerabdrücke.

## 9. App-Manager und Funktionsschalter

Der App-Manager ist die eine Stelle, an der alle Funktionen verwaltet werden. Vollständige Spezifikation: [apps.md](apps.md), Liste der Apps: [apps-katalog.md](apps-katalog.md).

- **Eingebaut:** Grundumfang (Voicemeeter-Funktionen, Treiber, Kanäle und Gruppen, Updates, Geräte-Wiedererkennung, Undo, Diagnose). Hier gibt es nur Schalter, keine Installation.
- **Apps:** Zusatzfunktionen als eigene Pakete auf GitHub. Zustände: verfügbar → wird geladen → installiert (an/aus) → Update verfügbar. Knöpfe: Installieren, Aktualisieren, An/Aus, Einstellungen, Entfernen. Abhängigkeiten zwischen Apps werden nach Rückfrage mitinstalliert.
- **Vorinstalliert:** Die vier Werkzeug-Apps des Voicemeeter-Umfangs (Macro-Buttons, Device-Checker, ASIO-Bridge, Voicemeeter-Import) liegen dem Installer bei. Der Potato-Umfang ist damit ohne Internet vollständig; Updates kommen trotzdem über den App-Manager.
- **Einstellungen** jeder App erzeugt der App-Manager aus ihren Parameterdefinitionen (gleiches Format wie `model/parameters.toml`). Eine App kann zusätzlich eine eigene Einstellungsseite mitbringen.
- **Funktionsschalter** gelten für eingebaute Funktionen und die Funktionen installierter Apps gleich: ID (z. B. `strip.gate`, `net.vban_midi`), Gruppe, Herkunft (`vm`, `core`, `extra`), Ebenen (global / Kanal / Bus / Szene), Neustart-Bedarf, Abhängigkeiten, Profilzugehörigkeit.
- Wirksamer Zustand = installiert **und** global an **und** Szene (falls gesetzt) **und** Kanal/Bus (falls gesetzt).
- Einschalten zieht Abhängigkeiten mit (bei Apps: Installation nach Rückfrage); Ausschalten fragt, ob abhängige Funktionen mit aus sollen.
- Einstellungen ausgeschalteter oder entfernter Apps bleiben im Profil; Entfernen fragt, ob sie gelöscht werden sollen.
- Profile: **Minimal** (keine Apps), **Voicemeeter-Potato-Umfang** (Standard; nur die vorinstallierten Werkzeug-Apps), **Streamer** (installiert die passenden Apps mit einem Klick), **Alles an**.
- Alle Schalter und App-Zustände sind Parameter (`feature.<id>`, `app.<id>.enabled`) und damit per API, MIDI, Macro, Hotkey und Szene steuerbar. Installieren und Entfernen geht nur aus der lokalen Oberfläche, nicht über die Fernsteuerung.

## 10. Oberfläche (Aufbau, nicht Gestaltung)

- Ansichten: **Pult** (links Hardware, Mitte virtuell, rechts Busse – frei umsortierbar), **Einfach**, **Experte** (jeder Parameter, aus dem Datenmodell generiert), **Kompakt/Streamer**, **Matrix**, **Kabel-Ansicht** (Knoten verbinden). Matrix und Kabel-Ansicht zeigen dasselbe Modell.
- Bedienregeln für alle Regler: Doppelklick = Standardwert, Rechtsklick = exakte Eingabe, Mausrad = Schritt, Shift + Mausrad = Feinschritt, Tooltip mit Bereich und Einheit, Tastatur: Pfeile/Bild/Pos1/Ende.
- Rückgängig/Wiederholen über Gesten-Gruppen (ein Fader-Zug = ein Schritt), A/B-Vergleich pro Modul.
- Deutsche Texte, Übersetzungsdateien je Sprache; Zahlen immer in Monospace mit Tabellenziffern.
- Barrierefreiheit: alle Controls mit ARIA-Rolle (`slider`, `switch`, `button`), `aria-valuetext` („−6,0 dB“), sichtbarer Fokus, Hoher-Kontrast-Theme, automatische Prüfung (axe-core) in der CI.

## 11. Updates und Release-Pipeline

### 11.1 Release-Inhalt (je GitHub-Release)

| Asset | Inhalt |
|---|---|
| `release-manifest.json` | Produkt, Version, Kanal, Plattform, Mindest-Updaterversion, Treiberversion, jede Datei mit Pfad, Größe und SHA-256, Pakete (voll und Delta) |
| `release-manifest.json.minisig` | minisign-Signatur (Ed25519 über BLAKE2b-512); vertrauenswürdiger Kommentar `klangwerk-release version=<v> file=release-manifest.json` |
| `KlangWerk-<v>-win-x64.zip` | Vollpaket (reproduzierbar gepackt) |
| `KlangWerk-<alt>-to-<v>-win-x64.zip` | Delta zur Vorversion: nur geänderte und neue Dateien, entfernte stehen im Manifest |
| `SHA256SUMS` + `SHA256SUMS.minisig` | Prüfsummen aller Release-Dateien |
| `KlangWerk-Setup-<v>.exe` | Erstinstallation (ab Phase 7) |
| `kwaudio-<treiberversion>.cab` | Treiberpaket (attestation-signiert), nur wenn sich die Treiberversion ändert (ab Phase 3) |

Erzeugt von `tools/release/make_release.py`, gelesen und geplant von `core/include/kw/update.hpp` (`ReleaseManifest`, `plan_update`, `pick_update`). Ein Delta gilt genau für eine Vorversion; passt es nicht zur installierten Version (z. B. eine Datei wurde verändert), lädt der Updater das Vollpaket.

Releases ohne Manifest werden vom Updater ignoriert (schützt vor alten Releases der Vorgängerversion im selben Repo).

App-Pakete und der App-Katalog liegen im selben Repository als eigene Releases (`app-<id>-v<version>` bzw. das fortlaufend ersetzte Release `catalog`). Sie haben kein KlangWerk-Manifest und stören den App-Updater daher nicht. Details: [apps.md](apps.md).

### 11.2 Ablauf im Client

1. **Prüfen** beim Start und alle `update.interval_h` Stunden (Standard 6): `GET /repos/{owner}/{repo}/releases?per_page=20` mit `If-None-Match` (ETag; 304-Antworten zählen nicht gegen das Rate-Limit), generischem User-Agent, ohne Token. Repo, Kanal, Proxy, Zeitfenster, „nur WLAN“ und übersprungene Versionen kommen aus den Einstellungen.
2. **Auswählen:** höchste SemVer-Version im gewählten Kanal (Stabil = kein Pre-Release; Beta = Pre-Release mit `-beta`/`-rc`; Nightly = alle Pre-Releases), größer als die laufende, nicht übersprungen, nicht als defekt markiert, mit Manifest.
3. **Anzeigen:** dezente Meldung in der Statusleiste, Changelog = Release-Text als Markdown.
4. **Herunterladen** im Hintergrund nach `%LOCALAPPDATA%\KlangWerk\updates\<v>\`: Manifest + Signatur → prüfen → mit dem Manifest der installierten Version vergleichen → Delta-Paket, wenn es genau zur installierten Version passt, sonst Vollpaket.
5. **Prüfen:** minisign-Signatur mit eingebautem öffentlichem Schlüssel, SHA-256 jeder Datei, Authenticode jeder EXE/DLL (Herausgeber laut Manifest). Fehler → alles verwerfen, Meldung im Protokoll.
6. **Einspielen:** Helfer prüft *erneut* (er ist die Vertrauensgrenze), baut `Program Files\KlangWerk\app-<v>\` auf (unveränderte Dateien werden aus der laufenden Version kopiert), markiert `<v>` als „ausstehend“.
7. **Umschalten:** sofort oder beim nächsten Beenden (Einstellung). Engine schreibt den Zustand nach `state/handover.json`, beendet sich, der Starter startet die neue Engine, die den Zustand exakt wiederherstellt. Ziel < 2 s Tonpause.
8. **Bestätigen:** die neue Version meldet nach 30 s fehlerfreiem Lauf (Engine-Zyklen laufen, UI verbunden) „gesund“ → wird aktuell, die Vorversion bleibt als Rückfall liegen, ältere werden gelöscht.

### 11.3 Automatischer Rollback

Der Helfer führt `C:\ProgramData\KlangWerk\install-state.json` (aktuell, vorherige, ausstehend, Startversuche, defekte Versionen). Startet die ausstehende Version zweimal nicht bis „gesund“, wird sie als defekt markiert und die vorherige wieder gestartet. „Vorherige Version wiederherstellen“ in der UI macht dasselbe von Hand. Die Logik ist plattformunabhängig in `core/` implementiert und getestet.

### 11.4 Treiber-Updates

- Treiber hat eine eigene Version (`version.json` → `driver`). Nur wenn sie im Manifest steigt, wird das Treiberpaket geladen und über den Helfer eingespielt (6.6). Sonst bleibt der Treiber unangetastet.
- App und Treiber tauschen beim Start ihre Protokollversion aus (`GET_VERSION`). Passt sie nicht, zeigt die UI eine klare Meldung und bietet die Treiberaktualisierung an; die Engine arbeitet ohne virtuelle Geräte weiter, statt abzustürzen.

### 11.5 GitHub Actions

- `ci.yml` (jeder Push/PR): Linux – Generator-Prüfung (Doku aktuell?), Kern bauen und testen, minisign-Kompatibilitätstest mit echtem `minisign`; Windows – Kern, Engine, Werkzeuge mit MSVC bauen und testen; später UI (Lint, Tests, Playwright) und Treiber (WDK, InfVerif).
- `release.yml` (Tag `v<SemVer>`, muss zu `version.json` passen): unter Windows bauen und installieren, Authenticode-signieren (wenn Secrets vorhanden), dann `make_release.py` (Vollpaket, Delta zur Vorversion, Manifest, `SHA256SUMS`), mit minisign signieren und gegen `keys/klangwerk-release.pub` prüfen, Changelog mit git-cliff (`cliff.toml`), Release anlegen (Pre-Release, wenn die Version ein `-` enthält). Manuell gestartet = Probelauf, Ergebnis nur als Artefakt.
- `apps.yml` (Tag `app-<id>-v*`): App bauen, Paket schnüren, Release anlegen, Katalog neu erzeugen, signieren und im Release `catalog` ersetzen.
- Secrets: `MINISIGN_SECRET_KEY` (erzeugt mit `tools/release/new_signing_key.py`: minisign-Format ohne Passwort, nur als Secret abgelegt, Kopie offline; der öffentliche Schlüssel liegt in `keys/klangwerk-release.pub` und wird beim Bauen in Updater und App-Manager eingebaut), Authenticode `WINDOWS_CERT_PFX_BASE64` + `WINDOWS_CERT_PASSWORD` (oder später Azure Trusted Signing / EV-Zertifikat im HSM), später ASIO-SDK-Quelle.

### 11.6 Einstellungen

Kanal (Stabil/Beta/Nightly), Modus (automatisch installieren / laden und fragen / nur melden / aus), Intervall, Version überspringen, nur WLAN, Zeitfenster, Proxy, Neustart-Zeitpunkt, Delta an/aus, Treiber-Updates an/aus, automatischer Rollback an/aus. Profile, Szenen, Presets und Einstellungen liegen außerhalb der Versionsordner und überleben jedes Update; Formatänderungen migrieren automatisch mit Sicherungskopie.

---

## 12. Ablage und Persistenz

| Ort | Inhalt |
|---|---|
| `C:\Program Files\KlangWerk\` | `KlangWerk.exe` (Starter), `app-<v>\` (je Version), `driver\<treiberversion>\` |
| `C:\ProgramData\KlangWerk\` | `install-state.json` (Helfer), Treiberzustand |
| `%APPDATA%\KlangWerk\` | `settings.json`, `profiles\`, `scenes\`, `presets\`, `themes\`, `midi\`, `macros\` |
| `%LOCALAPPDATA%\KlangWerk\` | `devices.json` (rechnerspezifische Gerätebindung), `state\` (Autosave, Übergabe), `logs\`, `diagnostics\`, `updates\`, `apps\` (installierte Apps je Version, Katalog-Cache, Downloads) |
| `C:\Program Files\KlangWerk\bundled-apps\` | vom Installer beigelegte App-Pakete (Macro-Buttons, Device-Checker, ASIO-Bridge, Voicemeeter-Import) |

Profile tragen `format_version`; beim Laden einer älteren Version wird migriert und vorher `*.bak-<zeitstempel>` angelegt. **Voicemeeter-XML-Import:** Zuordnung über die `vm`-Namen des Datenmodells, nicht zuordenbare Einträge landen in einem Importbericht. Für die Umsetzung werden echte Beispieldateien benötigt (offene Frage, abweichungen.md).

## 13. Projektstruktur

```
KlangWerk/
├─ version.json              App-, Treiber- und Protokollversionen
├─ CMakeLists.txt            Kern, Engine, Werkzeuge, Tests (Windows + Linux)
├─ CMakePresets.json
├─ cmake/                    Abhängigkeiten (gepinnt), Compiler-Warnungen
├─ keys/                     öffentlicher Release-Schlüssel (minisign)
├─ model/                    parameters.toml, features.toml, apps.toml, generate.py
├─ core/                     portabler C++-Kern: Datenmodell, Update-Logik, später DSP/Graph/VBAN/Skript
├─ engine/                   klangwerk-engine (Phase 2: Windows-Backends)
├─ tools/kwtool/             Entwickler-CLI (Parameter, Signaturen, Manifeste)
├─ tools/release/            Release-Skripte (Manifest, Assets, Prüfsummen)
├─ tests/                    Unit-Tests (doctest), data/ = signierte Testdaten (make_vectors.py)
├─ ui/                       Web-UI (nach Design-Freigabe)
├─ shell/                    UI-Host Win32 + WebView2
├─ launcher/                 KlangWerk.exe (Starter)
├─ helper/                   Helfer-Dienst
├─ driver/                   kwaudio.sys (WDK)
├─ asio/                     virtueller ASIO-Treiber
├─ remote/                   Remote-DLL (C-ABI)
├─ apps/                     offizielle Apps (je Ordner: app.toml, README.md, CHANGELOG.md, icon.svg, params.toml, Code, UI-Teil, Assets); erstes Gerüst: kw.soundboard
├─ sdk/                      Modul-Schnittstelle (C-ABI) und UI-Erweiterungs-API für Apps
├─ installer/                Inno-Setup-Skript
├─ docs/                     Architektur, Datenmodell, Referenzen, Design
└─ .github/workflows/        ci.yml, apps.yml, release.yml
```

## 14. Qualitätssicherung

| Ebene | Inhalt |
|---|---|
| Unit-Tests (Kern, Linux + Windows) | Datenmodell, Funktionsschalter, SemVer, SHA-256, minisign, Manifest-Delta, Rollback-Logik; ab Phase 2/4: EQ-Kurven gegen analytische Werte, Kompressor-Kennlinie, Bus-Modus-Matrizen, Resampler-Frequenzgang/Aliasing, Drift-Regler, VBAN-Kodierung, Skriptparser |
| Sanitizer | ASan/UBSan, ThreadSanitizer, RealtimeSanitizer (Clang) für den Echtzeitpfad des Kerns |
| Integration | Loopback-Latenzmessung (Impuls → Kabel → Kreuzkorrelation), Geräte ab-/anstecken, Engine-Übergabe bei Update, Profil-Migration mit Golden-Files |
| UI | Komponententests, Playwright gegen Mock-Engine, Screenshot-Vergleich, axe-core |
| Treiber | Abschnitt 6.7 |
| Dauerlauf | 24 h mit Standard-Layout, Aussetzer-Protokoll muss leer sein |

## 15. Risiken und offene Punkte

| Risiko | Auswirkung | Gegenmaßnahme |
|---|---|---|
| EV-Zertifikat und Partner-Center-Konto fehlen | Treiber nur im Testsigning-Modus nutzbar | früh beantragen; bis dahin Entwicklung mit Testsigning |
| Kernel-Treiber-Fehler | Bluescreen beim Nutzer | Driver Verifier, Fuzzing der IOCTLs, lange Beta |
| Undokumentierte App-Routing-Schnittstelle ändert sich | App-Routing fällt aus | eigener Schalter, Versions-Erkennung, Rückfall Process-Loopback |
| Kernel Streaming gerätespezifisch | einzelne Geräte instabil | nach WASAPI/ASIO, Geräte-Ausnahmeliste |
| DPC-Latenz schlechter Treiber auf Nutzer-PCs | Aussetzer trotz korrekter Engine | Diagnose mit Ursache, Auto-Latenz-Test schlägt sicheren Puffer vor |
| WebView2-Speicherbedarf | Kritik bei schwachen PCs | UI schließbar, Engine schlank |
| Voicemeeter-Verhalten nicht öffentlich dokumentiert (Swift, Loopback, Koeffizienten der Bus-Modi, Reverb-Presets) | Abweichungen im Detail | Annahmen dokumentiert, Koeffizienten im Expertenmodus änderbar; Vergleichsmessungen mit dem Original durch den Auftraggeber |
| ASIO-SDK-Lizenz | darf nicht ins öffentliche Repo | Secret-geschützter Download in der CI |
| Plugin-Abstürze (VST3) | Engine-Absturz | Zustandssicherung, später Plugin-Sandbox |

## 16. Phasenplan

| Phase | Inhalt | Lauffähiger Stand am Ende |
|---|---|---|
| **1** | Architektur, Datenmodell + Generator, Funktionskatalog, App-Manager-Spezifikation + App-Katalog, Paket- und Katalog-Werkzeuge, Projektgerüst, Kern mit Update-Logik, AppHost und Katalog-Client (Kern), CI- und Release-Workflow, Design-Entwürfe | Generator + Kern-Tests grün; `kwtool` zeigt alle Parameter/Schalter; Release-Workflow erzeugt signiertes Manifest; App-Workflow erzeugt Paket + Katalog |
| **2** | Engine: WASAPI shared/exclusive, MME, DS, KS, ASIO; Takt/Drift/Resampler; Basis-Mixer mit Matrix; freie Rate und Puffer; Steuerprotokoll; Updater-Client (Windows); Starter + Helfer (Updates); AppHost und Katalog-Client aus dem Kern in die Engine einbinden | Engine mischt echte Geräte, steuerbar per `kwtool`; erste Auslieferung als Update; erste Test-App installierbar |
| **3** | Treiber: 1 Kabel im Testsigning → VAIO-Paare + Extra-Kabel + Hi-Fi-Kabel; virtueller ASIO; Device-Checker; ASIO-Bridge | virtuelle Geräte in Windows sichtbar, Ton fließt, Latenz gemessen |
| **4** | Strip- und Bus-DSP, Bus-Modi, Master-EQ, Limiter, Intellipan, Voice-Modeler, Karaoke | volles Pult ohne Effekte |
| **5** | Reverb, MultiTap-Delay, Multiband, FX1/FX2, Recorder/Player, VBAN (Audio, Text, MIDI, Serial, Video) | Aufnahme und Netzwerk mit VBAN-Gegenstellen geprüft |
| **6** | MIDI, Macro-Buttons, Remote-DLL, Web-Fernsteuerung, MQTT, Hotkeys | Fernsteuerung vollständig |
| **7** | UI-Feinschliff (Einfach/Experte/Kompakt), Profile, Installer, Signierung; restliche Apps laut [apps-katalog.md](apps-katalog.md) (Spalte „Phase“) | Release-Kandidat |

Die UI wächst ab Phase 2 mit (nach Freigabe der Entwürfe); Phase 7 ist Feinschliff, nicht Erstbau. Nach jeder Phase: Liste fertig/offen und Fortschreibung von [abweichungen.md](abweichungen.md).
