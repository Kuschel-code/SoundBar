# Funktionsschalter

> Automatisch erzeugt von `model/generate.py` – nicht von Hand bearbeiten. Änderungen in `model/*.toml` vornehmen und den Generator ausführen.

**126 Funktionen** · 88 eingebaut · 38 in 21 Apps ([apps-katalog.md](apps-katalog.md))

- **Lieferung**: eingebaut (nur Schalter) oder als App über den App-Manager.
- **Standard** = Zustand beim ersten Start (Profil „Voicemeeter-Potato-Umfang“).
- **Profile**: M = Minimal, P = Voicemeeter-Potato-Umfang, S = Streamer; „Alles an“ enthält alles.
- **Ebenen**: g = global, s = Kanal, b = Bus, z = Szene.
- **Neustart**: device = nur das Gerät, engine = Engine, driver = Treiber; leer = sofort.
- Jede Funktion ist zusätzlich als Parameter `feature.<id>` steuerbar.

## Treiber & Geräte

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `drv.vaio_in` | Virtuelle Eingänge (VAIO-In) | eingebaut | Voicemeeter | an | MPS | g | device |  | Wiedergabegeräte für Apps, deren Ton als virtueller Kanal im Pult ankommt. |
| `drv.vaio_out` | Virtuelle Ausgänge (VAIO-Out) | eingebaut | Voicemeeter | an | MPS | g | device |  | Aufnahmegeräte, auf denen die virtuellen Busse für Apps wie Discord oder OBS erscheinen. |
| `drv.vaio_hw_inputs` | VAIO auf Hardware-Eingängen | eingebaut | Voicemeeter | aus | – | gs | device |  | Jeder Hardware-Eingang kann zusätzlich als virtuelles Gerät erscheinen (wie die VAIO-Extension, ohne Lizenz). |
| `drv.vaio_a_buses` | VAIO auf A-Bussen | eingebaut | Voicemeeter | aus | – | gb | device |  | Jeder Hardware-Bus kann zusätzlich als virtuelles Aufnahmegerät erscheinen. |
| `drv.cables` | Extra-Kabel (Cable, A, B, C, D …) | eingebaut | Voicemeeter | an | PS | g | device |  | Unabhängige virtuelle Kabel: was in die Wiedergabeseite geht, kommt auf der Aufnahmeseite heraus. Einzelne Kabel über cable[n].enabled. |
| `drv.hifi` | Hi-Fi-Kabel | eingebaut | Voicemeeter | an | P | g | device |  | Bit-genaues Kabel ohne Resampler bis 384 kHz. |
| `drv.asio_bridge` | ASIO-Bridge | App ASIO-Bridge | Voicemeeter | an (vorinstalliert) | P | g |  | `drv.hifi`, `api.asio` | Leitet das Hi-Fi-Kabel direkt auf ein ASIO-Gerät. |
| `drv.virtual_asio` | Virtueller ASIO-Treiber | eingebaut | Voicemeeter | an | P | g | device |  | ASIO-Zugang für DAWs zu den virtuellen Geräten und zum Patch-Insert. |
| `drv.device_checker` | Device-Checker | App Device-Checker | Voicemeeter | an (vorinstalliert) | PS | g |  |  | Werkzeug, das alle virtuellen Geräte, ihren Zustand und ihr Format zeigt und ändert. |
| `api.mme` | Treiber-API MME | eingebaut | Voicemeeter | an | MPS | g | engine |  | Geräte über die alte Windows-Multimedia-Schnittstelle (größte Kompatibilität). |
| `api.dsound` | Treiber-API DirectSound | eingebaut | KlangWerk | aus | – | g | engine |  | Geräte über DirectSound (im Original nicht vorhanden). |
| `api.wasapi_shared` | Treiber-API WASAPI geteilt | eingebaut | Voicemeeter | an | MPS | g | engine |  | WDM-Geräte im geteilten Modus – andere Apps können das Gerät weiter nutzen. |
| `api.wasapi_exclusive` | Treiber-API WASAPI exklusiv | eingebaut | Voicemeeter | an | MPS | g | engine |  | WDM-Geräte exklusiv – geringere Latenz, Gerät für andere Apps gesperrt. |
| `api.ks` | Treiber-API Kernel Streaming | eingebaut | Voicemeeter | an | PS | g | engine |  | Direkter Zugriff auf den Audiotreiber ohne Windows-Mixer. |
| `api.asio` | Treiber-API ASIO | eingebaut | Voicemeeter | an | PS | g | engine |  | Geräte über ASIO-Treiber der Hersteller. |

## Engine

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `eng.swift` | Swift-Modus (experimentell) | eingebaut | Voicemeeter | aus | – | g | engine |  | Rechnet in Teilblöcken mit eigenem Timer – geringere Latenz auf virtuellen Wegen, mehr CPU. |
| `eng.drift_comp` | Takt-Drift-Ausgleich | eingebaut | Voicemeeter | an | MPS | g |  |  | Gleicht die minimal unterschiedlichen Takte unabhängiger Geräte aus. |
| `eng.resample` | Resampling pro Gerät | eingebaut | Voicemeeter | an | MPS | g | engine |  | Geräte dürfen eine andere Samplerate als die Engine haben. |
| `eng.sum64` | 64-bit-Summierung | eingebaut | KlangWerk | aus | – | gb |  |  | Busse summieren in doppelter Genauigkeit. |
| `eng.sr_follow` | Samplerate folgen (bit-genau) | eingebaut | Zusatz | aus | – | gb | device | `eng.resample` | Ein Ausgang übernimmt die Samplerate der Quelle, statt zu resampeln. |
| `eng.auto_latency` | Auto-Latenz | App Auto-Latenz | Zusatz | nicht installiert | – | g |  |  | Testlauf, der den kleinsten stabilen Puffer pro Gerät vorschlägt. |
| `eng.auto_restart` | Auto-Restart bei Geräteverlust | eingebaut | Voicemeeter | an | MPS | g |  |  | Engine startet selbst neu, wenn A1 oder ein anderes Gerät wegfällt und wiederkommt. |
| `eng.delayed_start` | Verzögerter Start | eingebaut | Voicemeeter | an | MPS | g |  |  | Engine wartet nach der Anmeldung, bis Audiogeräte bereit sind (Standard 5 s). |

## Strip-Module

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `strip.intellipan_color` | Intellipan: Farbe/Stimme | eingebaut | Voicemeeter | an | PS | gsz |  |  | XY-Feld für 3-Band-Klangfarbe und kleinen Hall. |
| `strip.intellipan_pos` | Intellipan: Position/3D | eingebaut | Voicemeeter | an | PS | gsz |  |  | Stereo-Position, optional 3D-binaural (nur Stereo). |
| `strip.intellipan_mod` | Intellipan: Modulation | eingebaut | Voicemeeter | an | P | gsz |  |  | Chorus-artige Modulation über XY-Feld. |
| `strip.comp` | Kompressor | eingebaut | Voicemeeter | an | PS | gsz |  |  | Dynamikkompressor mit Einfach-Knopf und allen Einzelparametern. |
| `strip.gate` | Gate | eingebaut | Voicemeeter | an | PS | gsz |  |  | Noise-Gate mit Sidechain-Bandpass. |
| `strip.denoiser` | Denoiser | eingebaut | Voicemeeter | an | PS | gsz |  |  | Klassische Rauschminderung, Stärke 0 … 10. |
| `strip.ai_denoise` | KI-Rauschfilter | App KI-Rauschfilter | Zusatz | nicht installiert | S | gsz |  |  | Lokales neuronales Modell (RNNoise oder DeepFilterNet), Stärke 0 … 100 %. |
| `strip.voice` | Voice-Modeler | eingebaut | Voicemeeter | an | PS | gsz |  |  | Tonhöhe und Formant ±12 Halbtöne mit Dry/Wet. |
| `strip.deesser` | De-Esser | App Stimm-Werkzeuge | Zusatz | nicht installiert | S | gsz |  |  | Dämpft scharfe S-Laute. |
| `strip.expander` | Expander | App Stimm-Werkzeuge | Zusatz | nicht installiert | – | gsz |  |  | Senkt leise Anteile sanfter ab als ein Gate. |
| `strip.exciter` | Exciter | App Stimm-Werkzeuge | Zusatz | nicht installiert | – | gsz |  |  | Fügt Obertöne für mehr Präsenz hinzu. |
| `strip.saturation` | Sättigung | App Stimm-Werkzeuge | Zusatz | nicht installiert | – | gsz |  |  | Band- oder Röhren-artige Sättigung. |
| `strip.eq6` | 6-Band-EQ | eingebaut | Voicemeeter | an | PS | gsz |  |  | Parametrischer EQ pro Kanal mit Peak, Shelf, Pass, Notch und Bandpass. |
| `strip.eq3` | 3-Band-EQ | eingebaut | Voicemeeter | an | PS | gsz |  |  | Bass/Mitten/Höhen auf virtuellen Kanälen. |
| `strip.limiter` | Limiter | eingebaut | Voicemeeter | an | PS | gsz |  |  | Kanal-Limiter, Typ gelb oder grün (5 ms Lookahead). |
| `strip.karaoke` | Karaoke | eingebaut | Voicemeeter | an | P | gsz |  |  | Entfernt die Stimme aus Musik (K-m, K-1, K-2, Kv). |
| `strip.pan51` | 5.1-Panner | eingebaut | Voicemeeter | an | P | gsz |  |  | Positioniert virtuelle Kanäle im 5.1-Feld. |
| `strip.app_mixer` | App-Mixer | eingebaut | Voicemeeter | an | PS | gsz |  |  | Lautstärke und Mute der Apps, die auf ein virtuelles Gerät spielen. |
| `strip.fx_sends` | FX-Sends | eingebaut | Voicemeeter | an | PS | gsz |  |  | Sends zu Reverb, Delay, FX1 und FX2. |
| `strip.mc` | M.C (Center stumm) | eingebaut | Voicemeeter | an | P | gsz |  |  | Schaltet den Center-Kanal eines Mehrkanal-Signals stumm. |
| `strip.ducking` | Ducking / Sidechain | App Ducking | Zusatz | nicht installiert | S | gsz |  |  | Senkt Musik oder Spiel automatisch ab, wenn das Mikro spricht. |
| `strip.loudnorm` | Lautheits-Normalisierung | App Lautheit (LUFS) | Zusatz | nicht installiert | S | gsbz |  |  | Regelt einen Kanal oder Bus langsam auf eine Ziel-Lautheit (LUFS). |

## Bus-Module

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `bus.eq` | Master-EQ | eingebaut | Voicemeeter | an | PS | gbz |  |  | 6 Zellen pro Kanal × 8 Kanäle mit Trim und Delay pro Kanal. |
| `bus.modes` | Bus-Modi | eingebaut | Voicemeeter | an | PS | gbz |  |  | Mix Down, Repeat, Up Mix, Composite, Kanal-Only-Modi. |
| `bus.composite` | Composite-Patch | eingebaut | Voicemeeter | an | P | g |  | `bus.modes` | Setzt 8 Bus-Kanäle aus beliebigen Eingangskanälen zusammen. |
| `bus.limiter` | Bus-Limiter | eingebaut | Voicemeeter | an | PS | gbz |  |  | Limiter am Bus-Ausgang. |
| `bus.peak_remover` | Peak-Remover | eingebaut | Voicemeeter | an | P | gbz |  |  | Fängt einzelne Spitzen ab, bevor sie clippen. |
| `bus.delay` | Output-Delay | eingebaut | Voicemeeter | an | PS | gbz |  |  | Verzögert einen Bus, z. B. um Bild und Ton anzugleichen. |
| `bus.crossfeed` | Kopfhörer-Crossfeed | App Kopfhörer | Zusatz | nicht installiert | – | gbz |  |  | Mischt etwas Links in Rechts und umgekehrt für natürlicheres Hören. |
| `bus.hrtf` | HRTF-Surround | App Kopfhörer | Zusatz | nicht installiert | – | gbz |  |  | Virtueller 7.1-Klang auf Kopfhörern, eigene SOFA-Dateien ladbar. |
| `bus.autoeq` | AutoEQ-Import | App Kopfhörer | Zusatz | nicht installiert | – | gbz |  | `bus.eq` | Übernimmt Kopfhörer-Korrekturen aus AutoEQ- oder Equalizer-APO-Dateien. |
| `bus.shaker` | Bass-Shaker-Bus | App Bass-Shaker | Zusatz | nicht installiert | – | gb |  |  | Bus-Typ mit Tiefpass, Kompressor und Delay-Ausgleich für Körperschallwandler. |

## Effekte

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `fx.reverb` | Reverb | eingebaut | Voicemeeter | an | PS | gz |  |  | Hall-Effekt-Bus mit Presets, Pre-Delay, Early Reflections und 3-Band-EQ. |
| `fx.delay` | MultiTap-Delay | eingebaut | Voicemeeter | an | P | gz |  |  | 8 Stereo-Taps mit Tempo-Werkzeugen. |
| `fx.mbcomp` | Multiband-Kompressor | eingebaut | Voicemeeter | an | P | gz |  |  | 5-Band-Kompressor, wahlweise statt des Delays. |
| `fx.external` | Externe FX1/FX2 | eingebaut | Voicemeeter | an | P | gz |  |  | Send/Return über Gerätekanäle zu externen Effektgeräten. |
| `fx.vst3` | VST3-Plugins | App VST3-Plugins | Zusatz | nicht installiert | – | gsbz |  |  | VST3-Plugins pro Kanal und Bus einhängen. |

## Aufnahme & Wiedergabe

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `rec.recorder` | Recorder | eingebaut | Voicemeeter | an | PS | g |  |  | Aufnahme als WAV, BWF, AIFF, MP3 oder FLAC. |
| `rec.player` | Player | eingebaut | Voicemeeter | an | PS | g |  |  | Spielt Dateien auf beliebige Busse. |
| `rec.prerecord` | Pre-Recording-Puffer | eingebaut | Voicemeeter | an | P | g |  | `rec.recorder` | Hält die letzten Sekunden vor dem Aufnahmestart vor. |
| `rec.replay` | Replay-Puffer | App Replay-Puffer | Zusatz | nicht installiert | S | gb |  |  | Die letzten X Sekunden jedes Busses laufen im RAM mit und lassen sich per Hotkey speichern. |
| `rec.soundboard` | Soundboard | App Soundboard | Zusatz | nicht installiert | S | gz |  | `ch.type_player` | Pads spielen Sounddateien über einen eigenen Kanal im Pult – mit Abspielarten, Pegel, Blenden und Choke-Gruppen. |
| `rec.soundboard_rec` | Soundboard: Pad aufnehmen | App Soundboard | Zusatz | nicht installiert | S | g |  | `rec.soundboard` | Nimmt einen Kanal oder Bus direkt auf ein Pad auf, auf Wunsch mit den Sekunden vor dem Druck. |
| `rec.soundboard_cue` | Soundboard: Vorhören | App Soundboard | Zusatz | nicht installiert | S | g |  | `rec.soundboard` | Spielt ein Pad nur auf dem Abhör-Bus, ohne dass Stream oder Call es hören. |
| `rec.soundboard_keys` | Soundboard: Tastenkürzel | App Soundboard | Zusatz | nicht installiert | S | g |  | `rec.soundboard`, `ctl.hotkeys` | Systemweites Tastenkürzel je Pad, registriert über die globalen Hotkeys. |

## Netzwerk

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `net.vban` | VBAN | eingebaut | Voicemeeter | an | P | g |  |  | Audio und Steuerung über das Netzwerk, kompatibel zu VBAN-Gegenstellen. |
| `net.vban_audio` | VBAN-Audio-Streams | eingebaut | Voicemeeter | an | P | gz |  | `net.vban` | Ein- und ausgehende Audio-Streams; einzelne Streams über vban.in/out[n].on. |
| `net.vban_text` | VBAN-Text | eingebaut | Voicemeeter | an | P | g |  | `net.vban` | Fernsteuerbefehle als Text über VBAN. |
| `net.vban_midi` | VBAN-MIDI | eingebaut | Voicemeeter | an | P | g |  | `net.vban` | MIDI-Nachrichten über VBAN. |
| `net.vban_serial` | VBAN-Serial | eingebaut | Voicemeeter | an | P | g |  | `net.vban` | Serielle Schnittstelle über VBAN. |
| `net.vban_video` | VBAN-Video | App VBAN-Video | Voicemeeter | nicht installiert | – | g |  | `net.vban` | Bildschirmübertragung über VBAN. |
| `net.web_remote` | Web-Fernsteuerung | App Web-Fernsteuerung | Zusatz | nicht installiert | S | g |  | `ctl.remote_api` | Lokale Web-Oberfläche fürs Handy im WLAN, mit PIN. |
| `net.mqtt` | MQTT | App MQTT / Home Assistant | Zusatz | nicht installiert | – | g |  | `ctl.remote_api` | Zustand und Befehle über MQTT, z. B. für Home Assistant. |

## Steuerung

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `ctl.midi` | MIDI-Mapping | eingebaut | Voicemeeter | an | PS | gz |  |  | Fader, Knöpfe, EQ und Transport auf MIDI-Controller legen, mit Feedback. |
| `ctl.macro` | Macro-Buttons | App Macro-Buttons | Voicemeeter | an (vorinstalliert) | PS | g |  |  | Frei belegbare Knöpfe mit Skripten und vielen Auslösern. |
| `ctl.gamepad` | Gamepad-Auslöser | App Macro-Buttons | Voicemeeter | an (vorinstalliert) | P | g |  | `ctl.macro` | Bis zu 4 XInput-Gamepads als Auslöser für Macro-Buttons. |
| `ctl.hid` | HID-Auslöser | App Macro-Buttons | Voicemeeter | an (vorinstalliert) | P | g |  | `ctl.macro` | Beliebige HID-Geräte als Auslöser. |
| `ctl.audio_trigger` | Audio-Trigger | App Macro-Buttons | Voicemeeter | an (vorinstalliert) | P | g |  | `ctl.macro` | Pegelschwellen mit Haltezeit als Auslöser. |
| `ctl.dmx` | DMX512 | App Macro-Buttons | Voicemeeter | nicht installiert | – | g |  | `ctl.macro` | Lichtsteuerung über DMX512 an einer seriellen Schnittstelle. |
| `ctl.remote_api` | Remote-API | eingebaut | Voicemeeter | an | MPS | g |  |  | Steuerung über DLL, Named Pipe und WebSocket (Stream Deck, Touch Portal, Skripte). |
| `ctl.volume_keys` | Windows-Lautstärketasten | eingebaut | Voicemeeter | an | PS | g |  |  | Lautstärketasten der Tastatur steuern einen wählbaren Bus. |
| `ctl.hotkeys` | Globale Hotkeys | App Macro-Buttons | Zusatz | nicht installiert | S | g |  |  | Systemweite Tastenkürzel für Szenen, Mute, Replay und Befehle. |

## Oberfläche & Analyse

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `ui.meters` | Pegelanzeigen | eingebaut | Voicemeeter | an | MPS | gsb |  |  | Peak, RMS, Peak-Hold und Clip-Anzeige. |
| `ui.spectrum` | Spektrum | App Analyse | Zusatz | nicht installiert | S | gsb |  |  | Echtzeit-Spektrum pro Kanal und Bus, auch hinter EQ-Kurven. |
| `ui.spectrogram` | Spektrogramm | App Analyse | Zusatz | nicht installiert | – | gsb |  |  | Frequenzverlauf über die Zeit. |
| `ui.loudness` | LUFS/True-Peak | App Lautheit (LUFS) | Zusatz | nicht installiert | S | gsb |  |  | Lautheit nach EBU R128 und True-Peak. |
| `ui.correlation` | Korrelationsmesser | App Analyse | Zusatz | nicht installiert | – | gsb |  |  | Phasen- und Korrelationsanzeige. |
| `ui.views` | Einfach-/Experten-Ansicht | eingebaut | KlangWerk | an | MPS | g |  |  | Umschaltung zwischen reduzierter und vollständiger Ansicht. |
| `ui.console` | Pult-Layout | eingebaut | Voicemeeter | an | MPS | g |  |  | Hardware links, virtuelle Kanäle in der Mitte, Busse rechts. |
| `ui.compact` | Kompakt-Ansicht | eingebaut | Zusatz | aus | S | g |  |  | Nur ausgewählte Kanäle und Busse, z. B. für Streamer. |
| `ui.matrix_view` | Matrix-Ansicht | eingebaut | KlangWerk | an | MPS | g |  |  | Routing als Tabelle: Kanäle × Ausgänge mit Pegel pro Feld. |
| `ui.cable_view` | Kabel-Ansicht | eingebaut | KlangWerk | an | P | g |  |  | Routing als Knoten, verbunden per Drag & Drop. |
| `ui.tooltips` | Tooltips | eingebaut | Voicemeeter | an | MPS | g |  |  | Kontexthilfe zu jedem Regler mit Bereich und Einheit. |
| `ui.tray` | Tray | eingebaut | Voicemeeter | an | MPS | g |  |  | Symbol im Infobereich, auch wenn das Fenster geschlossen ist. |
| `ui.autostart` | Autostart | eingebaut | Voicemeeter | an | MPS | g |  |  | Option, KlangWerk mit Windows zu starten. |
| `ui.always_on_top` | Immer im Vordergrund | eingebaut | Voicemeeter | an | MPS | g |  |  | Option, das Fenster über anderen zu halten. |
| `ui.gui_lock` | GUI-Sperre | eingebaut | Voicemeeter | an | MPS | g |  |  | Sperrt die Oberfläche gegen versehentliche Änderungen. |

## Kanäle & Gruppen

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `ch.hot_add` | Kanäle im Betrieb anlegen | eingebaut | KlangWerk | an | MPS | g |  |  | Kanäle und Busse hinzufügen, löschen, duplizieren ohne Engine-Neustart. |
| `ch.type_app` | Kanaltyp App | eingebaut | KlangWerk | an | PS | g |  |  | Kanal, der den Ton bestimmter Apps abfängt. |
| `ch.type_loopback` | Kanaltyp Loopback | eingebaut | KlangWerk | an | PS | g |  |  | Kanal, der mitnimmt, was auf einem Ausgabegerät läuft. |
| `ch.type_network` | Kanaltyp Netzwerk | eingebaut | KlangWerk | an | P | g |  | `net.vban_audio` | VBAN-Eingangsstream als Kanal. |
| `ch.type_player` | Kanaltyp Player | eingebaut | KlangWerk | an | PS | g |  | `rec.player` | Datei-Player oder Soundboard-App als eigener Kanal. |
| `ch.type_bus_return` | Kanaltyp Bus-Return | eingebaut | KlangWerk | an | P | g |  |  | Bus-Ausgang wieder als Eingang, mit Rückkopplungsschutz. |
| `ch.direct_out` | Direct Outs | eingebaut | KlangWerk | an | PS | gs |  |  | Kanal direkt auf eigene Geräte ausgeben, ohne Bus. |
| `ch.insert` | Inserts | eingebaut | KlangWerk | an | P | gs |  |  | Externer Effekt oder Plugin vor oder nach den eigenen Modulen. |
| `ch.fallback` | Ersatzgeräte | eingebaut | KlangWerk | an | MPS | gsb |  |  | Springt ein, wenn das Hauptgerät fehlt. |
| `grp.folder` | Ordner-Gruppen | eingebaut | KlangWerk | an | PS | g |  |  | Kanäle einklappbar zusammenfassen. |
| `grp.link` | Link-Gruppen | eingebaut | KlangWerk | an | PS | gz |  |  | Verbundene Kanäle bewegen sich gemeinsam. |
| `grp.vca` | VCA-Gruppen | eingebaut | KlangWerk | an | P | gz |  |  | Gruppenfader steuert Mitglieder, ohne das Signal zu summieren. |
| `grp.submix` | Submix-Gruppen | eingebaut | KlangWerk | an | P | gz |  |  | Gruppe mit eigenem Summen-Bus, eigenen Modulen und Ausgang. |

## Updates

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `upd.auto` | Auto-Update | eingebaut | KlangWerk | an | MPS | g |  |  | Prüft GitHub-Releases und aktualisiert ohne Neuinstallation. |
| `upd.channel` | Update-Kanal wählbar | eingebaut | KlangWerk | an | MPS | g |  | `upd.auto` | Stabil, Beta oder Nightly. |
| `upd.delta` | Delta-Updates | eingebaut | KlangWerk | an | MPS | g |  | `upd.auto` | Lädt nur geänderte Dateien. |
| `upd.driver` | Treiber-Updates | eingebaut | KlangWerk | an | MPS | g |  | `upd.auto` | Aktualisiert den Treiber, wenn sich seine Version ändert – ohne Neuinstallation. |
| `upd.rollback` | Automatischer Rollback | eingebaut | KlangWerk | an | MPS | g |  | `upd.auto` | Kehrt zur vorherigen Version zurück, wenn die neue nicht sauber startet. |

## Komfort

| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |
|---|---|---|---|---|---|---|---|---|---|
| `cmf.app_routing` | App-Routing im Mixer | App App-Routing | Zusatz | nicht installiert | S | g |  |  | Laufende Apps per Auswahl einem Kanal zuweisen, ohne Windows-Einstellungen. |
| `cmf.scenes` | Szenen/Snapshots | App Szenen | Zusatz | nicht installiert | S | g |  |  | Komplette Mixer-Zustände speichern und mit Überblendung abrufen. |
| `cmf.scene_auto` | Szenen-Automatik | App Szenen | Zusatz | nicht installiert | S | g |  | `cmf.scenes` | Wechselt die Szene, wenn ein bestimmtes Programm startet. |
| `cmf.device_recognition` | Geräte-Wiedererkennung | eingebaut | Zusatz | an | MPS | g |  |  | Erkennt Geräte nach Umstecken oder Treiber-Update und verbindet sie wieder. |
| `cmf.undo` | Undo/Redo | eingebaut | Zusatz | an | MPS | g |  |  | Macht jede Mixer-Änderung rückgängig. |
| `cmf.ab_compare` | A/B-Vergleich | App A/B-Vergleich | Zusatz | nicht installiert | – | g |  |  | Zwei Einstellungen eines EQs oder Effekts vergleichen. |
| `cmf.diagnostics` | Diagnose-Protokoll | eingebaut | Zusatz | an | MPS | g |  |  | Aussetzer mit Zeit, Gerät und Ursache protokollieren und exportieren. |
| `cmf.vm_import` | Voicemeeter-XML-Import | App Voicemeeter-Import | KlangWerk | an (vorinstalliert) | P | g |  |  | Übernimmt Einstellungen aus einer Voicemeeter-Settings-Datei. |
