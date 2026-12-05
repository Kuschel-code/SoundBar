# App-Katalog

> Automatisch erzeugt von `model/generate.py` – nicht von Hand bearbeiten. Änderungen in `model/*.toml` vornehmen und den Generator ausführen.

**21 Apps**, davon 4 vorinstalliert. Quelle: GitHub `Kuschel-code/KlangWerk` – App-Releases `app-{id}-v{version}`, Paket `{id}-{version}.kwapp`, Katalog im Release `catalog`. Spezifikation: [apps.md](apps.md).

## Übersicht

| App | Kategorie | Teile | Funktionen | Parameter | Profile | Vorinstalliert | Phase |
|---|---|---|---|---|---|---|---|
| **ASIO-Bridge**<br>`kw.asio-bridge` | Werkzeuge | Dienst, UI-Teil | 1 | 6 | P | ja | 3 |
| **Device-Checker**<br>`kw.device-checker` | Werkzeuge | UI-Teil | 1 | 0 | PS | ja | 3 |
| **Analyse**<br>`kw.analyzer` | Analyse | Audio-Modul, UI-Teil | 3 | 3 | S |  | 4 |
| **Ducking**<br>`kw.ducking` | Audio-Module | Audio-Modul, UI-Teil | 1 | 6 | S |  | 4 |
| **Stimm-Werkzeuge**<br>`kw.voice-tools` | Stimme | Audio-Modul, UI-Teil | 4 | 13 | S |  | 4 |
| **Lautheit (LUFS)**<br>`kw.loudness` | Analyse | Audio-Modul, UI-Teil | 2 | 7 | S |  | 5 |
| **Replay-Puffer**<br>`kw.replay` | Aufnahme & Wiedergabe | Audio-Modul, UI-Teil | 1 | 3 | S |  | 5 |
| **VBAN-Video**<br>`kw.vban-video` | Netzwerk | Dienst, UI-Teil | 1 | 6 | – |  | 5 |
| **Macro-Buttons**<br>`kw.macro-buttons` | Steuerung | Dienst, UI-Teil | 6 | 8 | PS | ja | 6 |
| **MQTT / Home Assistant**<br>`kw.mqtt` | Netzwerk | Dienst, UI-Teil | 1 | 7 | – |  | 6 |
| **Szenen**<br>`kw.scenes` | Komfort | Dienst, UI-Teil | 2 | 3 | S |  | 6 |
| **Soundboard**<br>`kw.soundboard` | Aufnahme & Wiedergabe | Audio-Modul, UI-Teil | 4 | 33 | S |  | 6 |
| **Web-Fernsteuerung**<br>`kw.web-remote` | Netzwerk | Dienst, UI-Teil | 1 | 6 | S |  | 6 |
| **A/B-Vergleich**<br>`kw.ab-compare` | Komfort | UI-Teil | 1 | 0 | – |  | 7 |
| **KI-Rauschfilter**<br>`kw.ai-denoise` | Stimme | Audio-Modul, UI-Teil | 1 | 2 | S |  | 7 |
| **App-Routing**<br>`kw.app-routing` | Komfort | Dienst, UI-Teil | 1 | 0 | S |  | 7 |
| **Auto-Latenz**<br>`kw.auto-latency` | Werkzeuge | Dienst, UI-Teil | 1 | 3 | – |  | 7 |
| **Bass-Shaker**<br>`kw.bass-shaker` | Audio-Module | Audio-Modul, UI-Teil | 1 | 4 | – |  | 7 |
| **Kopfhörer**<br>`kw.headphones` | Kopfhörer & Raum | Audio-Modul, UI-Teil | 3 | 6 | – |  | 7 |
| **Voicemeeter-Import**<br>`kw.vm-import` | Werkzeuge | UI-Teil | 1 | 0 | P | ja | 7 |
| **VST3-Plugins**<br>`kw.vst3-host` | Audio-Module | Audio-Modul, UI-Teil | 1 | 1 | – |  | 7 |

## Apps im Einzelnen

### Macro-Buttons (`kw.macro-buttons`)

Frei belegbare Knöpfe mit Skripten; Auslöser per Tastatur, Maus, Gamepad, MIDI, HID oder Pegel, Aktionen bis zum DMX-Licht.

- **Kategorie:** Steuerung · **Phase:** 6 · **vorinstalliert**
- **Teile:** Dienst, UI-Teil
- **Funktionen:** Macro-Buttons (`ctl.macro`), Gamepad-Auslöser (`ctl.gamepad`), HID-Auslöser (`ctl.hid`), Audio-Trigger (`ctl.audio_trigger`), DMX512 (`ctl.dmx`), Globale Hotkeys (`ctl.hotkeys`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern; Befehle ausführen (Profil laden, Engine neu starten); Globale Tastenkürzel; Tastendrücke an andere Programme senden; Gamepads lesen; HID-Geräte lesen; Serielle Schnittstellen nutzen; MIDI-Geräte nutzen; Programme starten
- **Parameterbereiche:** `macro`
- **Braucht:** –

### Device-Checker (`kw.device-checker`)

Zeigt alle virtuellen KlangWerk-Geräte mit Treiberzustand und Format und ändert das Format.

- **Kategorie:** Werkzeuge · **Phase:** 3 · **vorinstalliert**
- **Teile:** UI-Teil
- **Funktionen:** Device-Checker (`drv.device_checker`)
- **Berechtigungen:** Mixer-Zustand lesen; Virtuelle Geräte über den Helfer-Dienst konfigurieren
- **Parameterbereiche:** –
- **Braucht:** –

### ASIO-Bridge (`kw.asio-bridge`)

Leitet das Hi-Fi-Kabel bit-genau auf ein ASIO-Gerät, mit Pass-Through- und Direct-Modus.

- **Kategorie:** Werkzeuge · **Phase:** 3 · **vorinstalliert**
- **Teile:** Dienst, UI-Teil
- **Funktionen:** ASIO-Bridge (`drv.asio_bridge`)
- **Berechtigungen:** Mixer-Zustand lesen; Einen eigenen ASIO-Treiber laden
- **Parameterbereiche:** `hifi[].bridge`
- **Braucht:** –

### Stimm-Werkzeuge (`kw.voice-tools`)

De-Esser, Expander, Exciter und Sättigung für Sprachkanäle.

- **Kategorie:** Stimme · **Phase:** 4
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** De-Esser (`strip.deesser`), Expander (`strip.expander`), Exciter (`strip.exciter`), Sättigung (`strip.saturation`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `strip[].deesser`, `strip[].exciter`, `strip[].expander`, `strip[].saturation`
- **Braucht:** –

### KI-Rauschfilter (`kw.ai-denoise`)

Entfernt Lüfter, Tastatur und Raumrauschen mit einem lokalen neuronalen Netz (RNNoise, optional DeepFilterNet).

- **Kategorie:** Stimme · **Phase:** 7
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** KI-Rauschfilter (`strip.ai_denoise`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `strip[].ai_denoise`
- **Braucht:** –

### Ducking (`kw.ducking`)

Senkt Musik oder Spiel automatisch ab, sobald das Mikrofon spricht.

- **Kategorie:** Audio-Module · **Phase:** 4
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Ducking / Sidechain (`strip.ducking`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `strip[].duck`
- **Braucht:** –

### Lautheit (LUFS) (`kw.loudness`)

Lautheit nach EBU R128 mit True-Peak und automatischer Normalisierung auf eine Ziel-Lautheit.

- **Kategorie:** Analyse · **Phase:** 5
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** LUFS/True-Peak (`ui.loudness`), Lautheits-Normalisierung (`strip.loudnorm`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `analysis`, `bus[].loudnorm`, `strip[].loudnorm`
- **Braucht:** –

### Analyse (`kw.analyzer`)

Spektrum, Spektrogramm und Korrelationsmesser für jeden Kanal und Bus.

- **Kategorie:** Analyse · **Phase:** 4
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Spektrum (`ui.spectrum`), Spektrogramm (`ui.spectrogram`), Korrelationsmesser (`ui.correlation`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `analysis`
- **Braucht:** –

### Kopfhörer (`kw.headphones`)

Crossfeed, virtueller 7.1-Surround über HRTF mit eigenen SOFA-Dateien und AutoEQ-Import.

- **Kategorie:** Kopfhörer & Raum · **Phase:** 7
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Kopfhörer-Crossfeed (`bus.crossfeed`), HRTF-Surround (`bus.hrtf`), AutoEQ-Import (`bus.autoeq`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten; Dateien in Dokumente/Aufnahmen lesen und schreiben
- **Parameterbereiche:** `bus[].autoeq`, `bus[].crossfeed`, `bus[].hrtf`
- **Braucht:** –

### Bass-Shaker (`kw.bass-shaker`)

Bus-Typ mit Tiefpass, Kompressor und Delay-Ausgleich für Körperschallwandler im Simulator.

- **Kategorie:** Audio-Module · **Phase:** 7
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Bass-Shaker-Bus (`bus.shaker`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten
- **Parameterbereiche:** `bus[].shaker`
- **Braucht:** –

### Szenen (`kw.scenes`)

Komplette Mixer-Zustände speichern, mit Überblendung abrufen und beim Programmstart automatisch wechseln.

- **Kategorie:** Komfort · **Phase:** 6
- **Teile:** Dienst, UI-Teil
- **Funktionen:** Szenen/Snapshots (`cmf.scenes`), Szenen-Automatik (`cmf.scene_auto`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern; Erkennen, welche Programme laufen
- **Parameterbereiche:** `app`, `scene`
- **Braucht:** –

### Replay-Puffer (`kw.replay`)

Die letzten Sekunden jedes Busses laufen im Speicher mit und lassen sich per Tastendruck sichern.

- **Kategorie:** Aufnahme & Wiedergabe · **Phase:** 5
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Replay-Puffer (`rec.replay`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten; Dateien in Dokumente/Aufnahmen lesen und schreiben
- **Parameterbereiche:** `replay`
- **Braucht:** –

### Soundboard (`kw.soundboard`)

Pads, die Sounds über einen eigenen Kanal in Stream, Call oder Kopfhörer spielen – mit Tastenkürzeln, Vorhören und Aufnahme direkt aufs Pad.

- **Kategorie:** Aufnahme & Wiedergabe · **Phase:** 6
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** Soundboard (`rec.soundboard`), Soundboard: Pad aufnehmen (`rec.soundboard_rec`), Soundboard: Vorhören (`rec.soundboard_cue`), Soundboard: Tastenkürzel (`rec.soundboard_keys`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten; Dateien in Dokumente/Aufnahmen lesen und schreiben
- **Parameterbereiche:** `soundboard`, `soundboard.page[]`, `soundboard.page[].pad[]`
- **Braucht:** `kw.macro-buttons`

### Web-Fernsteuerung (`kw.web-remote`)

Das Pult im Handy-Browser, im WLAN, mit PIN-Kopplung.

- **Kategorie:** Netzwerk · **Phase:** 6
- **Teile:** Dienst, UI-Teil
- **Funktionen:** Web-Fernsteuerung (`net.web_remote`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern; Im Heimnetz senden und empfangen
- **Parameterbereiche:** `remote.web`
- **Braucht:** –

### MQTT / Home Assistant (`kw.mqtt`)

Zustand und Befehle über MQTT, mit Home-Assistant-Discovery.

- **Kategorie:** Netzwerk · **Phase:** 6
- **Teile:** Dienst, UI-Teil
- **Funktionen:** MQTT (`net.mqtt`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern; Im Heimnetz senden und empfangen; Mit dem Internet verbinden
- **Parameterbereiche:** `remote.mqtt`
- **Braucht:** –

### App-Routing (`kw.app-routing`)

Laufende Apps per Auswahl einem Kanal zuweisen, ohne die Windows-Einstellungen zu öffnen.

- **Kategorie:** Komfort · **Phase:** 7
- **Teile:** Dienst, UI-Teil
- **Funktionen:** App-Routing im Mixer (`cmf.app_routing`)
- **Berechtigungen:** Mixer-Zustand lesen; Ton anderer Apps abgreifen und deren Ausgabegerät ändern; Erkennen, welche Programme laufen
- **Parameterbereiche:** –
- **Braucht:** –

### Auto-Latenz (`kw.auto-latency`)

Testlauf, der den kleinsten stabilen Puffer pro Gerät findet und vorschlägt.

- **Kategorie:** Werkzeuge · **Phase:** 7
- **Teile:** Dienst, UI-Teil
- **Funktionen:** Auto-Latenz (`eng.auto_latency`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern; Befehle ausführen (Profil laden, Engine neu starten)
- **Parameterbereiche:** `engine.auto_latency`
- **Braucht:** –

### VST3-Plugins (`kw.vst3-host`)

VST3-Plugins pro Kanal und Bus einhängen, mit Plugin-Fenstern.

- **Kategorie:** Audio-Module · **Phase:** 7
- **Teile:** Audio-Modul, UI-Teil
- **Funktionen:** VST3-Plugins (`fx.vst3`)
- **Berechtigungen:** Audio im Engine-Prozess verarbeiten; Dateien in Dokumente/Aufnahmen lesen und schreiben
- **Parameterbereiche:** `strip[].insert`
- **Braucht:** –

### VBAN-Video (`kw.vban-video`)

Überträgt den Bildschirm per VBAN an andere Rechner.

- **Kategorie:** Netzwerk · **Phase:** 5
- **Teile:** Dienst, UI-Teil
- **Funktionen:** VBAN-Video (`net.vban_video`)
- **Berechtigungen:** Mixer-Zustand lesen; Bildschirm aufnehmen; Im Heimnetz senden und empfangen
- **Parameterbereiche:** `vban.video`
- **Braucht:** –

### Voicemeeter-Import (`kw.vm-import`)

Übernimmt Einstellungen aus einer Voicemeeter-Settings-Datei (XML) und zeigt, was nicht zugeordnet werden konnte.

- **Kategorie:** Werkzeuge · **Phase:** 7 · **vorinstalliert**
- **Teile:** UI-Teil
- **Funktionen:** Voicemeeter-XML-Import (`cmf.vm_import`)
- **Berechtigungen:** Mixer-Einstellungen ändern; Dateien in Dokumente/Aufnahmen lesen und schreiben
- **Parameterbereiche:** –
- **Braucht:** –

### A/B-Vergleich (`kw.ab-compare`)

Zwei Einstellungen eines EQs oder Effekts speichern und per Klick vergleichen.

- **Kategorie:** Komfort · **Phase:** 7
- **Teile:** UI-Teil
- **Funktionen:** A/B-Vergleich (`cmf.ab_compare`)
- **Berechtigungen:** Mixer-Zustand lesen; Mixer-Einstellungen ändern
- **Parameterbereiche:** –
- **Braucht:** –

## Zusatzfunktionen, die eingebaut bleiben

Diese Funktionen stammen aus dem Zusatz-Abschnitt, hängen aber so eng an Engine oder Bedienung, dass sie keine App sind:

- Samplerate folgen (bit-genau) (`eng.sr_follow`)
- Kompakt-Ansicht (`ui.compact`)
- Geräte-Wiedererkennung (`cmf.device_recognition`)
- Undo/Redo (`cmf.undo`)
- Diagnose-Protokoll (`cmf.diagnostics`)

## Berechtigungen

| Schlüssel | Bedeutung | Technisch durchgesetzt |
|---|---|---|
| `audio.process` | Audio im Engine-Prozess verarbeiten | angezeigt |
| `audio.apps` | Ton anderer Apps abgreifen und deren Ausgabegerät ändern | angezeigt |
| `control.read` | Mixer-Zustand lesen | ja |
| `control.write` | Mixer-Einstellungen ändern | ja |
| `control.commands` | Befehle ausführen (Profil laden, Engine neu starten) | ja |
| `network.lan` | Im Heimnetz senden und empfangen | angezeigt |
| `network.internet` | Mit dem Internet verbinden | angezeigt |
| `input.hotkeys` | Globale Tastenkürzel | angezeigt |
| `input.send_keys` | Tastendrücke an andere Programme senden | angezeigt |
| `device.gamepad` | Gamepads lesen | angezeigt |
| `device.hid` | HID-Geräte lesen | angezeigt |
| `device.serial` | Serielle Schnittstellen nutzen | angezeigt |
| `device.midi` | MIDI-Geräte nutzen | angezeigt |
| `process.watch` | Erkennen, welche Programme laufen | angezeigt |
| `process.launch` | Programme starten | angezeigt |
| `screen.capture` | Bildschirm aufnehmen | angezeigt |
| `files.user` | Dateien in Dokumente/Aufnahmen lesen und schreiben | angezeigt |
| `asio.device` | Einen eigenen ASIO-Treiber laden | angezeigt |
| `system.devices` | Virtuelle Geräte über den Helfer-Dienst konfigurieren | ja |
