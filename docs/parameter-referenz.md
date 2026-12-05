# Parameter-Referenz

> Automatisch erzeugt von `model/generate.py` – nicht von Hand bearbeiten. Änderungen in `model/*.toml` vornehmen und den Generator ausführen.

**478 Parameter** · 99 Voicemeeter-Namen · 42 Annahmen (A)

- **Standard** = Voicemeeter-Wert. Ein Wert pro Index gilt bei Feldern (z. B. EQ-Zellen).
- **Bereich** = Standardbereich (Voicemeeter). **Grenze** = äußerster Bereich im Expertenmodus („=“: wie Bereich).
- **Schritt** = Mausrad / Shift + Mausrad; in Klammern der Regelweg (log, sqrt, fader).
- **Neustart**: device = nur das Gerät, engine = Engine, driver = Treiber.
- **Schalter**: Funktionsschalter, an dem der Parameter hängt; bei Apps zusätzlich die App.
- **A** hinter dem Namen: Standardwert ist eine Annahme, siehe [abweichungen.md](abweichungen.md).
- `[]` im Pfad = Index (Kanal, Bus, Zelle …). Voicemeeter-Namen gelten zusätzlich, Groß-/Kleinschreibung egal, Index in `[]` oder `()`.

## Bereiche

- Programm (`app`): 11 Parameter
- Oberfläche (`ui`): 18 Parameter
- Audio-Engine (`engine`): 30 Parameter
- Start-Layout (erster Start / Zurücksetzen) (`layout`): 8 Parameter
- Eingangskanal (Strip) (`strip`): 120 Parameter
- Ausgang (Bus) (`bus`): 51 Parameter
- Virtuelles Mixer-Gerät (VAIO) (`vaio`): 12 Parameter
- Extra-Kabel (`cable`): 14 Parameter
- Hi-Fi-Kabel (`hifi`): 14 Parameter
- fx (`fx`): 42 Parameter
- Recorder / Player (`recorder`): 18 Parameter
- Replay-Puffer (`replay`): 3 Parameter
- Netzwerk (VBAN) (`vban`): 34 Parameter
- MIDI-Mapping (`midi`): 6 Parameter
- Macro-Buttons (`macro`): 8 Parameter
- Windows-Lautstärketasten (`volkeys`): 3 Parameter
- Fernsteuerung (`remote`): 17 Parameter
- Szenen (`scene`): 2 Parameter
- Updates (`update`): 14 Parameter
- Analyse (`analysis`): 5 Parameter
- Diagnose (`diag`): 4 Parameter
- Undo/Redo (`undo`): 1 Parameter
- Geräte-Wiedererkennung (`devices`): 1 Parameter
- Gruppe (`group`): 9 Parameter
- Soundboard (`soundboard`): 33 Parameter

## Programm (`app`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `app.language` | Sprache | `de` | `de` · `en` | = |  |  |  |  |  |
| `app.start_with_windows` | Mit Windows starten | aus | an/aus | = |  |  |  | `ui.autostart` |  |
| `app.show_on_start` | Beim Start anzeigen | an | an/aus | = |  |  |  |  |  |
| `app.tray` | Im Infobereich laufen | aus | an/aus | = |  |  |  | `ui.tray` |  |
| `app.always_on_top` | Immer im Vordergrund | aus | an/aus | = |  |  |  | `ui.always_on_top` |  |
| `app.gui_lock` | Oberfläche sperren | aus | an/aus | = |  |  |  | `ui.gui_lock` |  |
| `app.load_on_start` | Einstellungen beim Start laden | an | an/aus | = |  |  |  |  |  |
| `app.start_profile` | Profil beim Start | leer | Datei/Ordner | = |  |  |  |  |  |
| `app.start_scene` | Szene beim Start | leer | Text | = |  |  |  | `cmf.scenes`<br>App Szenen |  |
| `app.remote_gain_cap` | Remote-Gain begrenzen auf<br><sub>Original: Option ‚auf 0 dB begrenzen‘; hier frei</sub> | 12 | −60 … 12 | −144 … 48 | 0.5 | dB |  |  |  |
| `app.tooltips` | Kontexthilfe (Tooltips) | an | an/aus | = |  |  |  | `ui.tooltips` |  |

## Oberfläche (`ui`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `ui.view` | Ansicht | `console` | `console` · `simple` · `expert` · `compact` · `matrix` · `cables` | = |  |  |  |  |  |
| `ui.theme` | Theme | `dark` | `dark` · `light` · `contrast` · `custom` | = |  |  |  |  |  |
| `ui.theme_file` | Eigenes Theme (JSON) | leer | Datei/Ordner | = |  |  |  |  |  |
| `ui.accent` | Akzentfarbe<br><sub>Wert hängt vom freigegebenen Design ab</sub> | „#7FA7E8“ | #RRGGBB | = |  |  |  |  |  |
| `ui.density` | Dichte | `compact` | `compact` · `comfortable` | = |  |  |  |  |  |
| `ui.scale` | Skalierung | 100 | 75 … 200 | 50 … 300 | 5 | % |  |  |  |
| `ui.animations` | Animationen | an | an/aus | = |  |  |  |  |  |
| `ui.anim_ms` | Dauer Ein-/Ausklappen | 120 | 100 … 150 | 0 … 1000 | 10 | ms |  |  |  |
| `ui.disabled_mode` | Ausgeschaltete Module | `hide` | `hide` · `grey` | = |  |  |  |  |  |

### Pegelanzeigen (`ui.meter`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `ui.meter.fps` | Bildrate | 60 | 15 … 240 | = | 1 | fps |  | `ui.meters` |  |
| `ui.meter.peak_hold` | Peak-Hold | 1500 | 0 … 10000; −1 = unendlich | 0 … 60000 | 100 | ms |  | `ui.meters` |  |
| `ui.meter.decay` | Abfallrate | 20 | 3 … 96 | 1 … 300 | 1 | dB/s |  | `ui.meters` |  |
| `ui.meter.floor` | Skalen-Untergrenze | −60 | −96 … −24 | −144 … −12 | 1 | dB |  | `ui.meters` |  |
| `ui.meter.rms_ms` | RMS-Fenster | 300 | 50 … 3000 | = | 10 | ms |  | `ui.meters` |  |
| `ui.meter.clip_dbfs` | Clip-Schwelle | 0 | −6 … 0 | −24 … 6 | 0.1 | dB |  | `ui.meters` |  |
| `ui.meter.hot_dbfs` | Gelb ab | −6 | −24 … 0 | = | 0.5 | dB |  | `ui.meters` |  |
| `ui.meter.clip_reset` | Clip-Anzeige zurücksetzen | `click` | `click` · `timed` | = |  |  |  | `ui.meters` |  |
| `ui.meter.unit` | Anzeige in | `db` | `db` · `percent` | = |  |  |  | `ui.meters` |  |

## Audio-Engine (`engine`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.sr_source` | Quelle der Haupt-Samplerate | `a1` | `a1` · `preferred` | = |  |  | engine |  |  |
| `engine.sr` | Bevorzugte Samplerate | 48000 | 32000 … 192000 | 8000 … 768000 | 1 | Hz | engine |  | `Option.sr` |
| `engine.asio_sr_mode` | ASIO-Samplerate | `driver` | `driver` · `force` | = |  |  | engine | `api.asio` | `Option.ASIOsr` |
| `engine.wdm_exclusive_in` | WDM-Eingänge exklusiv | aus | an/aus | = |  |  | engine |  | `Option.mode.exclusif` |
| `engine.resampler` | Resampler-Qualität (Standard) | `good` | `fast` · `good` · `best` · `off` | = |  |  |  | `eng.resample` |  |
| `engine.swift_div` | Swift: Teilblock **A** | `2` | `2` · `4` | = |  |  | engine | `eng.swift` |  |
| `engine.sum64` | 64-bit-Summierung | aus | an/aus | = |  |  |  | `eng.sum64` |  |
| `engine.slider_mode` | Fader-Modus **A** | `absolute` | `absolute` · `relative` | = |  |  |  |  | `Option.SliderMode` |
| `engine.monitor_on_sel` | Monitor bei SEL | aus | an/aus | = |  |  |  |  | `Option.MonitorOnSEL` |
| `engine.module_fade` | Überblendung beim Schalten | 10 | 0 … 100 | 0 … 1000 | 1 | ms |  |  |  |
| `engine.smoothing` | Parameter-Glättung (Standard) | 10 | 0 … 100 | 0 … 1000 | 1 | ms |  |  |  |
| `engine.start_delay` | Verzögerter Start | 5 | 0 … 60 | 0 … 600 | 0.5 | s |  | `eng.delayed_start` |  |
| `engine.priority` | Echtzeit-Priorität | `pro_audio` | `pro_audio` · `audio` · `normal` | = |  |  | engine |  |  |
| `engine.cpu_warn` | CPU-Warnschwelle | 70 | 10 … 100 | = | 1 | % |  |  |  |
| `engine.feedback_delay` | Rückkopplung mit 1 Block Verzögerung erlauben | aus | an/aus | = |  |  |  | `ch.type_bus_return` |  |

### Puffer pro Treiber-API (`engine.buffer`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.buffer.mme` | MME | 1024 | 128 … 2048 | 32 … 16384 | 1 | samples | engine | `api.mme` | `Option.buffer.mme` |
| `engine.buffer.dsound` | DirectSound **A** | 1024 | 128 … 2048 | 32 … 16384 | 1 | samples | engine | `api.dsound` |  |
| `engine.buffer.wdm` | WDM (WASAPI) | 512 | 128 … 2048 | 32 … 16384 | 1 | samples | engine |  | `Option.buffer.wdm` |
| `engine.buffer.ks` | Kernel Streaming | 512 | 128 … 2048 | 32 … 16384 | 1 | samples | engine | `api.ks` | `Option.buffer.ks` |
| `engine.buffer.asio` | ASIO | 0 | 128 … 2048; 0 = Treiberwert | 16 … 16384 | 1 | samples | engine | `api.asio` | `Option.buffer.asio` |

### Takt-Drift-Ausgleich (`engine.drift`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.drift.target_fill` | Ziel-Füllstand Ringpuffer | 50 | 25 … 75 | 10 … 90 | 1 | % |  | `eng.drift_comp` |  |
| `engine.drift.max_ppm` | Maximale Korrektur | 500 | 50 … 5000 | 1 … 20000 | 10 (log) | ppm |  | `eng.drift_comp` |  |
| `engine.drift.settle_s` | Regelzeit | 2 | 0.1 … 30 | = | 0.1 (log) | s |  | `eng.drift_comp` |  |

### Auto-Latenz-Test (`engine.auto_latency`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.auto_latency.min_buffer` | Kleinster getesteter Puffer | 64 | 16 … 512 | 16 … 4096 | 1 | samples |  | `eng.auto_latency`<br>App Auto-Latenz |  |
| `engine.auto_latency.test_s` | Testdauer pro Stufe | 20 | 5 … 300 | = | 1 | s |  | `eng.auto_latency`<br>App Auto-Latenz |  |
| `engine.auto_latency.margin` | Sicherheitszuschlag | 25 | 0 … 200 | = | 5 | % |  | `eng.auto_latency`<br>App Auto-Latenz |  |

### ASIO-Patch (`engine.asio`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.asio.max_io` | Maximale ASIO-Kanäle | 64 | 2 … 64 | 2 … 512 | 1 | ch | engine | `api.asio` |  |
| `engine.asio.a1_first_out` | A1: erster ASIO-Ausgang<br><sub>Original: A1 belegt fest die ersten 8 Ausgänge</sub> | 0 | 0 … 63 | 0 … 511 | 1 | ch | engine | `api.asio` |  |

### Composite-Patch (`engine.composite`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.composite.post` | Composite Post-Fader | aus | an/aus | = |  |  |  | `bus.composite` | `patch.postfadercomposite` |

### Composite-Patch (`engine.composite.ch`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `engine.composite.ch[].source` | Quellkanal<br><sub>Index des Eingangskanals über alle Strips; Voicemeeter: patch.composite[]</sub> | 0 | 1 … 64; 0 = Standard | 1 … 512 | 1 |  |  | `bus.composite` |  |

## Start-Layout (erster Start / Zurücksetzen) (`layout`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `layout.hw_inputs` | Hardware-Eingänge | 5 | 0 … 16 | 0 … 256 | 1 |  |  |  |  |
| `layout.virtual_inputs` | Virtuelle Eingänge | 3 | 0 … 8 | 0 … 64 | 1 |  |  |  |  |
| `layout.a_buses` | Hardware-Busse (A) | 5 | 1 … 8 | 0 … 64 | 1 |  |  |  |  |
| `layout.b_buses` | Virtuelle Busse (B) | 3 | 0 … 8 | 0 … 64 | 1 |  |  |  |  |
| `layout.cables` | Extra-Kabel | 5 | 0 … 32 | = | 1 |  |  | `drv.cables` |  |
| `layout.hifi_cables` | Hi-Fi-Kabel | 1 | 0 … 4 | 0 … 16 | 1 |  |  | `drv.hifi` |  |
| `layout.vban_in` | VBAN-Eingangsstreams | 8 | 0 … 32 | 0 … 256 | 1 |  |  | `net.vban_audio` |  |
| `layout.vban_out` | VBAN-Ausgangsstreams | 8 | 0 … 32 | 0 … 256 | 1 |  |  | `net.vban_audio` |  |

## Eingangskanal (Strip) (`strip`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].type` | Kanaltyp | `hardware` | `hardware` · `virtual` · `app` · `loopback` · `network` · `player` · `bus_return` | = |  |  |  |  |  |
| `strip[].label` | Name | leer | Text | = |  |  |  |  |  |
| `strip[].color` | Kanalfarbe | leer | #RRGGBB | = |  |  |  |  |  |
| `strip[].icon` | Symbol | leer | Text | = |  |  |  |  |  |
| `strip[].visible` | Sichtbar | an | an/aus | = |  |  |  |  |  |
| `strip[].gain` | Fader | 0 | −60 … 12 | −144 … 48 | 0.1 / 0.01 (fader) | dB |  |  |  |
| `strip[].mute` | Mute | aus | an/aus | = |  |  |  |  |  |
| `strip[].solo` | Solo | aus | an/aus | = |  |  |  |  |  |
| `strip[].mono` | Mono | aus | an/aus | = |  |  |  |  |  |
| `strip[].mc` | M.C (Center stumm) | aus | an/aus | = |  |  |  | `strip.mc` |  |
| `strip[].route[]` | Bus-Zuweisung<br><sub>Standard: A1 und B1 an (Start-Layout)</sub> | an · aus · aus · aus · aus · an · aus · aus (je Index); danach aus | an/aus | = |  |  |  |  | `Strip[].A1`<br>`Strip[].A2`<br>`Strip[].A3`<br>`Strip[].A4`<br>`Strip[].A5`<br>`Strip[].B1`<br>`Strip[].B2`<br>`Strip[].B3` |
| `strip[].layer[]` | Matrix-Pegel je Bus (Gain-Layer) | 0 | −60 … 12 | −144 … 48 | 0.1 / 0.01 (fader) | dB |  |  | `Strip[].GainLayer[]` |
| `strip[].layer_post[]` | Matrix-Abgriff Post-Fader | an | an/aus | = |  |  |  |  |  |
| `strip[].panel` | Intellipan-Ansicht **A** | `pos` | `color` · `pos` · `mod` | = |  |  |  |  |  |
| `strip[].denoiser` | Denoiser | 0 | 0 … 10 | = | 0.1 |  |  | `strip.denoiser` |  |
| `strip[].limit` | Limiter-Schwelle<br><sub>+12 dB = praktisch aus</sub> | 12 | −40 … 12 | −60 … 24 | 0.1 | dB |  | `strip.limiter` |  |
| `strip[].limit_type` | Limiter-Typ **A** | `yellow` | `yellow` · `green` | = |  |  |  | `strip.limiter` |  |
| `strip[].limit_lookahead` | Lookahead (grün) | 5 | 1 … 20 | 0.1 … 50 | 0.1 | ms |  | `strip.limiter` |  |
| `strip[].asio_insert` | Patch-Insert (virtueller ASIO)<br><sub>Original: patch.insert[] je Eingangskanal</sub> | aus | an/aus | = |  |  |  | `drv.virtual_asio` |  |
| `strip[].asio_insert_tap` | Patch-Insert-Abgriff | `pre` | `pre` · `post` | = |  |  |  | `drv.virtual_asio` |  |
| `strip[].apps_visible` | Sichtbare Apps im App-Mixer | 4 | 4 … 32 | 1 … 256 | 1 |  |  | `strip.app_mixer` |  |

### Eingang (`strip.in`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].in.device` | Gerät | leer | Gerät (in) | = |  |  | device |  |  |
| `strip[].in.api` | Treiber-API | `wasapi` | `auto` · `mme` · `dsound` · `wasapi` · `ks` · `asio` | = |  |  | device |  |  |
| `strip[].in.channels` | Kanäle | 2; virtual: 8 | 1 … 8 | 1 … 64 | 1 | ch | device |  |  |
| `strip[].in.select` | Kanalauswahl<br><sub>z. B. "3-4" für Eingang 3/4 eines Interfaces; leer = ab Kanal 1</sub> | leer | Text | = |  |  | device |  |  |
| `strip[].in.sr` | Samplerate | 0 | 8000 … 192000; 0 = wie Engine | 8000 … 768000 | 1 | Hz | device |  |  |
| `strip[].in.buffer` | Puffer | 0 | 128 … 2048; 0 = API-Standard | 32 … 16384 | 1 | samples | device |  |  |
| `strip[].in.resampler` | Resampler | `default` | `default` · `fast` · `good` · `best` · `off` | = |  |  |  | `eng.resample` |  |
| `strip[].in.asio_ch[]` | ASIO-Eingangskanal je Kanal<br><sub>Original: patch.asio[]</sub> | 0 | 1 … 64; 0 = automatisch | 1 … 512 | 1 |  |  | `api.asio` |  |
| `strip[].in.trim` | Trim | 0 | −24 … 24 | −60 … 60 | 0.1 | dB |  |  |  |
| `strip[].in.phase` | Phase umkehren | aus | an/aus | = |  |  |  |  |  |
| `strip[].in.fallback` | Ersatzgerät | leer | Gerät (in) | = |  |  |  | `ch.fallback` |  |
| `strip[].in.source` | Quelle<br><sub>App-Prozessnamen, Loopback-Gerät, VBAN-Stream, Datei, "soundboard" oder Bus – je nach Kanaltyp</sub> | leer | Text | = |  |  |  |  |  |
| `strip[].in.vaio` | Zusätzlich als virtuelles Gerät | aus | an/aus | = |  |  | device | `drv.vaio_hw_inputs` | `Strip[].VAIO` |

### Intellipan: Farbe/Stimme (`strip.ip_color`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].ip_color.x` | Farbe X | 0 | −0.5 … 0.5 | = | 0.01 |  |  | `strip.intellipan_color` | `Strip[].Color_x` |
| `strip[].ip_color.y` | Farbe Y | 0 | 0 … 1 | = | 0.01 |  |  | `strip.intellipan_color` | `Strip[].Color_y` |

### Position / 5.1-Panner (`strip.pan`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].pan.x` | Position X | 0 | −0.5 … 0.5 | = | 0.01 |  |  |  | `Strip[].Pan_x` |
| `strip[].pan.y` | Position Y | 0 | −0.5 … 0.5 | = | 0.01 |  |  |  | `Strip[].Pan_y` |
| `strip[].pan.binaural` | 3D binaural (nur Stereo) | aus | an/aus | = |  |  |  | `strip.intellipan_pos` |  |
| `strip[].pan.mode51` | 5.1-Modus | `normal` | `normal` · `mono` · `repeat_mono` · `repeat_stereo` · `mixdown` · `upmix` · `only` | = |  |  |  | `strip.pan51` |  |

### Intellipan: Modulation (`strip.ip_mod`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].ip_mod.x` | Modulation X | 0 | −0.5 … 0.5 | = | 0.01 |  |  | `strip.intellipan_mod` | `Strip[].fx_x` |
| `strip[].ip_mod.y` | Modulation Y | 0 | 0 … 1 | = | 0.01 |  |  | `strip.intellipan_mod` | `Strip[].fx_y` |

### Kompressor (`strip.comp`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].comp.amount` | Kompressor (Einfach-Knopf) | 0 | 0 … 10 | = | 0.1 |  |  | `strip.comp` | `Strip[].Comp` |
| `strip[].comp.gain_in` | Gain In | 0 | −24 … 24 | −48 … 48 | 0.1 | dB |  | `strip.comp` | `Strip[].Comp.GainIn` |
| `strip[].comp.ratio` | Ratio **A** | 1 | 1 … 8 | 1 … 100 | 0.1 (log) | x |  | `strip.comp` |  |
| `strip[].comp.threshold` | Threshold **A** | −20 | −40 … −3 | −80 … 0 | 0.1 | dB |  | `strip.comp` |  |
| `strip[].comp.attack` | Attack **A** | 10 | 0 … 200 | 0 … 2000 | 0.1 (sqrt) | ms |  | `strip.comp` |  |
| `strip[].comp.release` | Release **A** | 50 | 0 … 5000 | 0 … 20000 | 1 (sqrt) | ms |  | `strip.comp` |  |
| `strip[].comp.knee` | Knee **A** | 0.5 | 0 … 1 | = | 0.01 |  |  | `strip.comp` |  |
| `strip[].comp.gain_out` | Gain Out | 0 | −24 … 24 | −48 … 48 | 0.1 | dB |  | `strip.comp` | `Strip[].Comp.GainOut` |
| `strip[].comp.makeup` | Auto-Makeup | aus | an/aus | = |  |  |  | `strip.comp` |  |

### Gate (`strip.gate`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].gate.amount` | Gate (Einfach-Knopf) | 0 | 0 … 10 | = | 0.1 |  |  | `strip.gate` | `Strip[].Gate` |
| `strip[].gate.threshold` | Threshold | −60 | −60 … −10 | −96 … 0 | 0.1 | dB |  | `strip.gate` |  |
| `strip[].gate.damping` | Damping<br><sub>−60 dB = aus (Standard)</sub> | −60 | −60 … −10 | −96 … 0 | 0.1 | dB |  | `strip.gate` |  |
| `strip[].gate.bp_sidechain` | Sidechain-Bandpass | 0 | 100 … 4000; 0 = aus | 20 … 20000 | 1 (log) | Hz |  | `strip.gate` | `Strip[].Gate.BPSidechain` |
| `strip[].gate.bp_width` | Bandpass-Breite<br><sub>Original fest 1,5 Oktaven; im Expertenmodus frei</sub> | 1.5 | fest 1.5 | 0.25 … 6 | 0.05 | oct |  | `strip.gate` |  |
| `strip[].gate.attack` | Attack **A** | 0 | 0 … 1000 | 0 … 5000 | 0.1 (sqrt) | ms |  | `strip.gate` |  |
| `strip[].gate.hold` | Hold **A** | 500 | 0 … 5000 | 0 … 20000 | 1 (sqrt) | ms |  | `strip.gate` |  |
| `strip[].gate.release` | Release **A** | 1000 | 0 … 5000 | 0 … 20000 | 1 (sqrt) | ms |  | `strip.gate` |  |

### Voice-Modeler (`strip.voice`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].voice.on` | Voice-Modeler an | aus | an/aus | = |  |  |  | `strip.voice` |  |
| `strip[].voice.pitch` | Tonhöhe | 0 | −12 … 12 | −24 … 24 | 0.1 | st |  | `strip.voice` |  |
| `strip[].voice.formant` | Formant | 0 | −12 … 12 | −24 … 24 | 0.1 | st |  | `strip.voice` |  |
| `strip[].voice.drywet` | Dry/Wet **A** | 100 | −100 … 100 | = | 1 | % |  | `strip.voice` |  |

### 3-Band-EQ (`strip.eq3`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].eq3.bass` | Bass | 0 | −12 … 12 | −24 … 24 | 0.1 | dB |  | `strip.eq3` | `Strip[].EQGain1` |
| `strip[].eq3.mid` | Mitten | 0 | −12 … 12 | −24 … 24 | 0.1 | dB |  | `strip.eq3` | `Strip[].EQGain2` |
| `strip[].eq3.treble` | Höhen | 0 | −12 … 12 | −24 … 24 | 0.1 | dB |  | `strip.eq3` | `Strip[].EQGain3` |
| `strip[].eq3.bass_freq` | Bass-Frequenz **A** | 100 | fest 100 | 20 … 500 | 1 (log) | Hz |  | `strip.eq3` |  |
| `strip[].eq3.mid_freq` | Mitten-Frequenz **A** | 1000 | fest 1000 | 200 … 5000 | 1 (log) | Hz |  | `strip.eq3` |  |
| `strip[].eq3.treble_freq` | Höhen-Frequenz **A** | 8000 | fest 8000 | 2000 … 20000 | 1 (log) | Hz |  | `strip.eq3` |  |

### Karaoke (`strip.karaoke`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].karaoke.mode` | Karaoke-Modus | `off` | `off` · `k_m` · `k_1` · `k_2` · `k_v` | = |  |  |  | `strip.karaoke` | `Strip[].Karaoke` |
| `strip[].karaoke.low_hz` | Kv: untere Grenze<br><sub>Original fest 200 Hz</sub> | 200 | fest 200 | 20 … 2000 | 1 (log) | Hz |  | `strip.karaoke` |  |
| `strip[].karaoke.high_hz` | Kv: obere Grenze<br><sub>Original fest 4000 Hz</sub> | 4000 | fest 4000 | 500 … 20000 | 1 (log) | Hz |  | `strip.karaoke` |  |

### FX-Sends (`strip.send`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].send.reverb` | Send Reverb | 0 | 0 … 10 | = | 0.1 |  |  | `fx.reverb` | `Strip[].Reverb` |
| `strip[].send.delay` | Send Delay | 0 | 0 … 10 | = | 0.1 |  |  | `fx.delay` | `Strip[].Delay` |
| `strip[].send.fx1` | Send FX1 | 0 | 0 … 10 | = | 0.1 |  |  | `fx.external` | `Strip[].Fx1` |
| `strip[].send.fx2` | Send FX2 | 0 | 0 … 10 | = | 0.1 |  |  | `fx.external` | `Strip[].Fx2` |
| `strip[].send.reverb_post` | Reverb Post-Fader | aus | an/aus | = |  |  |  | `fx.reverb` | `Strip[].PostReverb` |
| `strip[].send.delay_post` | Delay Post-Fader | aus | an/aus | = |  |  |  | `fx.delay` | `Strip[].PostDelay` |
| `strip[].send.fx1_post` | FX1 Post-Fader | aus | an/aus | = |  |  |  | `fx.external` | `Strip[].PostFx1` |
| `strip[].send.fx2_post` | FX2 Post-Fader | aus | an/aus | = |  |  |  | `fx.external` | `Strip[].PostFx2` |

### 6-Band-EQ (`strip.eq`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].eq.on` | EQ an | aus | an/aus | = |  |  |  | `strip.eq6` |  |
| `strip[].eq.ab` | A/B-Speicher | `a` | `a` · `b` | = |  |  |  | `strip.eq6` |  |
| `strip[].eq.link` | Kanäle gekoppelt | an | an/aus | = |  |  |  | `strip.eq6` |  |

### 6-Band-EQ (`strip.eq.ch.cell`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].eq.ch[].cell[].on` | Zelle an | an | an/aus | = |  |  |  | `strip.eq6` | `Strip[].EQ.channel[].cell[].on` |
| `strip[].eq.ch[].cell[].type` | Filtertyp<br><sub>Voicemeeter-Typcodes für den XML-Import nach Beispieldateien zuordnen</sub> | `lshelf` · `peak` · `peak` · `peak` · `peak` · `hshelf` (je Index); danach `peak` | `peak` · `lshelf` · `hshelf` · `lp` · `hp` · `notch` · `bp` | = |  |  |  | `strip.eq6` |  |
| `strip[].eq.ch[].cell[].slope` | Flanke (Tief-/Hochpass) | `12` | `12` · `24` · `36` · `48` | = |  |  |  | `strip.eq6` |  |
| `strip[].eq.ch[].cell[].freq` | Frequenz **A** | 80 · 250 · 800 · 2500 · 6000 · 12000 (je Index); danach 1000 | 20 … 20000 | 10 … 24000 | 1 (log) | Hz |  | `strip.eq6` | `Strip[].EQ.channel[].cell[].f` |
| `strip[].eq.ch[].cell[].gain` | Verstärkung | 0 | −36 … 18 | −48 … 24 | 0.1 | dB |  | `strip.eq6` | `Strip[].EQ.channel[].cell[].gain` |
| `strip[].eq.ch[].cell[].q` | Güte (Q) **A** | 1 · 1.41 · 1.41 · 1.41 · 1.41 · 1 (je Index); danach 1.41 | 1 … 100 | 0.1 … 100 | 0.01 (log) |  |  | `strip.eq6` | `Strip[].EQ.channel[].cell[].q` |

### Direct Outs (`strip.direct`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].direct[].device` | Gerät | leer | Gerät (out) | = |  |  | device | `ch.direct_out` |  |
| `strip[].direct[].gain` | Pegel | 0 | −60 … 12 | −144 … 48 | 0.1 (fader) | dB |  | `ch.direct_out` |  |
| `strip[].direct[].delay` | Delay | 0 | 0 … 500 | 0 … 10000 | 0.1 | ms |  | `ch.direct_out` |  |
| `strip[].direct[].tap` | Abgriff | `post_fader` | `pre_fx` · `post_fx` · `post_fader` | = |  |  |  | `ch.direct_out` |  |
| `strip[].direct[].map` | Kanalzuordnung<br><sub>z. B. "1>3,2>4"</sub> | leer | Text | = |  |  |  | `ch.direct_out` |  |

### Insert (`strip.insert`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].insert.position` | Position | `post` | `pre` · `post` | = |  |  |  | `ch.insert` |  |
| `strip[].insert.plugin` | VST3-Plugin | leer | Datei/Ordner | = |  |  |  | `fx.vst3`<br>App VST3-Plugins |  |

### Ducking (`strip.duck`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].duck.source` | Auslöser-Kanal | leer | Text | = |  |  |  | `strip.ducking`<br>App Ducking |  |
| `strip[].duck.depth` | Absenkung | −12 | −60 … 0 | = | 0.5 | dB |  | `strip.ducking`<br>App Ducking |  |
| `strip[].duck.threshold` | Schwelle | −40 | −80 … 0 | = | 0.5 | dB |  | `strip.ducking`<br>App Ducking |  |
| `strip[].duck.attack` | Attack | 10 | 0 … 500 | 0 … 5000 | 1 (sqrt) | ms |  | `strip.ducking`<br>App Ducking |  |
| `strip[].duck.hold` | Haltezeit | 300 | 0 … 5000 | 0 … 30000 | 10 (sqrt) | ms |  | `strip.ducking`<br>App Ducking |  |
| `strip[].duck.release` | Release | 500 | 10 … 10000 | 1 … 60000 | 10 (sqrt) | ms |  | `strip.ducking`<br>App Ducking |  |

### KI-Rauschfilter (`strip.ai_denoise`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].ai_denoise.amount` | Stärke | 100 | 0 … 100 | = | 1 | % |  | `strip.ai_denoise`<br>App KI-Rauschfilter |  |
| `strip[].ai_denoise.model` | Modell | `rnnoise` | `rnnoise` · `deepfilter` | = |  |  |  | `strip.ai_denoise`<br>App KI-Rauschfilter |  |

### De-Esser (`strip.deesser`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].deesser.freq` | Frequenz | 6500 | 2000 … 16000 | = | 10 (log) | Hz |  | `strip.deesser`<br>App Stimm-Werkzeuge |  |
| `strip[].deesser.threshold` | Schwelle | −30 | −60 … 0 | = | 0.5 | dB |  | `strip.deesser`<br>App Stimm-Werkzeuge |  |
| `strip[].deesser.reduction` | Max. Absenkung | −6 | −24 … 0 | = | 0.5 | dB |  | `strip.deesser`<br>App Stimm-Werkzeuge |  |

### Expander (`strip.expander`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].expander.threshold` | Schwelle | −50 | −80 … 0 | = | 0.5 | dB |  | `strip.expander`<br>App Stimm-Werkzeuge |  |
| `strip[].expander.ratio` | Ratio | 2 | 1 … 10 | = | 0.1 (log) | x |  | `strip.expander`<br>App Stimm-Werkzeuge |  |
| `strip[].expander.attack` | Attack | 5 | 0 … 200 | = | 0.1 (sqrt) | ms |  | `strip.expander`<br>App Stimm-Werkzeuge |  |
| `strip[].expander.release` | Release | 200 | 10 … 5000 | = | 1 (sqrt) | ms |  | `strip.expander`<br>App Stimm-Werkzeuge |  |

### Exciter (`strip.exciter`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].exciter.amount` | Anteil | 0 | 0 … 100 | = | 1 | % |  | `strip.exciter`<br>App Stimm-Werkzeuge |  |
| `strip[].exciter.freq` | Ab Frequenz | 3000 | 1000 … 10000 | = | 10 (log) | Hz |  | `strip.exciter`<br>App Stimm-Werkzeuge |  |
| `strip[].exciter.harmonics` | Obertöne | `even` | `odd` · `even` · `both` | = |  |  |  | `strip.exciter`<br>App Stimm-Werkzeuge |  |

### Sättigung (`strip.saturation`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].saturation.drive` | Drive | 0 | 0 … 24 | 0 … 48 | 0.1 | dB |  | `strip.saturation`<br>App Stimm-Werkzeuge |  |
| `strip[].saturation.kind` | Art | `tape` | `tape` · `tube` · `soft` | = |  |  |  | `strip.saturation`<br>App Stimm-Werkzeuge |  |
| `strip[].saturation.mix` | Mischung | 100 | 0 … 100 | = | 1 | % |  | `strip.saturation`<br>App Stimm-Werkzeuge |  |

### Lautheits-Normalisierung (`strip.loudnorm`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `strip[].loudnorm.target` | Ziel | −16 | −36 … −6 | = | 0.5 | LUFS |  | `strip.loudnorm`<br>App Lautheit (LUFS) |  |
| `strip[].loudnorm.max_gain` | Max. Anhebung | 12 | 0 … 24 | = | 0.5 | dB |  | `strip.loudnorm`<br>App Lautheit (LUFS) |  |
| `strip[].loudnorm.speed` | Regelgeschwindigkeit | `slow` | `slow` · `medium` · `fast` | = |  |  |  | `strip.loudnorm`<br>App Lautheit (LUFS) |  |

## Ausgang (Bus) (`bus`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].type` | Bus-Typ | `hardware` | `hardware` · `virtual` · `shaker` | = |  |  |  |  |  |
| `bus[].label` | Name | leer | Text | = |  |  |  |  |  |
| `bus[].color` | Farbe | leer | #RRGGBB | = |  |  |  |  |  |
| `bus[].visible` | Sichtbar | an | an/aus | = |  |  |  |  |  |
| `bus[].gain` | Fader | 0 | −60 … 12 | −144 … 48 | 0.1 / 0.01 (fader) | dB |  |  |  |
| `bus[].mute` | Mute | aus | an/aus | = |  |  |  |  |  |
| `bus[].mono` | Mono-Knopf | `off` | `off` · `mono` · `swap` | = |  |  |  |  |  |
| `bus[].sel` | SEL (Matrix-Ebene) | aus | an/aus | = |  |  |  |  |  |
| `bus[].monitor` | Monitor-Bus | aus | an/aus | = |  |  |  |  |  |
| `bus[].mode` | Bus-Modus | `normal` | `normal` · `amix` · `bmix` · `repeat` · `composite` · `tvmix` · `upmix21` · `upmix41` · `upmix61` · `leftonly` · `rightonly` · `centeronly` · `lfeonly` · `rearonly` | = |  |  |  | `bus.modes` | `Bus[].Mode.Normal`<br>`Bus[].Mode.Amix`<br>`Bus[].Mode.Bmix`<br>`Bus[].Mode.Repeat`<br>`Bus[].Mode.Composite`<br>`Bus[].Mode.TVMix`<br>`Bus[].Mode.UpMix21`<br>`Bus[].Mode.UpMix41`<br>`Bus[].Mode.UpMix61`<br>`Bus[].Mode.LeftOnly`<br>`Bus[].Mode.RightOnly`<br>`Bus[].Mode.CenterOnly`<br>`Bus[].Mode.LFEOnly`<br>`Bus[].Mode.RearOnly` |
| `bus[].limit` | Bus-Limiter | 0 | −20 … 0 | −60 … 6 | 0.1 | dB |  | `bus.limiter` |  |
| `bus[].limit_type` | Limiter-Typ **A** | `yellow` | `yellow` · `green` | = |  |  |  | `bus.limiter` |  |
| `bus[].peak_remover` | Peak-Remover | aus | an/aus | = |  |  |  | `bus.peak_remover` |  |
| `bus[].delay` | Output-Delay | 0 | 0 … 500 | 0 … 10000 | 0.1 | ms |  | `bus.delay` | `Option.delay[]` |
| `bus[].vaio` | Zusätzlich als virtuelles Gerät | aus | an/aus | = |  |  | device | `drv.vaio_a_buses` |  |
| `bus[].sum64` | 64-bit-Summierung | aus | an/aus | = |  |  |  | `eng.sum64` |  |

### Ausgabegerät (`bus.out`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].out.device` | Gerät | leer | Gerät (out) | = |  |  | device |  |  |
| `bus[].out.api` | Treiber-API | `wasapi` | `auto` · `mme` · `dsound` · `wasapi` · `ks` · `asio` | = |  |  | device |  |  |
| `bus[].out.channels` | Bus-Kanäle | 8 | 1 … 8 | 1 … 64 | 1 | ch | device |  |  |
| `bus[].out.sr` | Samplerate | 0 | 8000 … 192000; 0 = wie Engine | 8000 … 768000 | 1 | Hz | device |  |  |
| `bus[].out.follow_sr` | Samplerate der Quelle folgen | aus | an/aus | = |  |  | device | `eng.sr_follow` |  |
| `bus[].out.buffer` | Puffer | 0 | 128 … 2048; 0 = API-Standard | 32 … 16384 | 1 | samples | device |  |  |
| `bus[].out.resampler` | Resampler | `default` | `default` · `fast` · `good` · `best` · `off` | = |  |  |  | `eng.resample` |  |
| `bus[].out.asio_first` | Erster ASIO-Ausgang<br><sub>Original: patch.OutA2[] … OutA5[]</sub> | 0 | 0 … 63 | 0 … 511 | 1 | ch |  | `api.asio` |  |
| `bus[].out.fallback` | Ersatzgerät | leer | Gerät (out) | = |  |  |  | `ch.fallback` |  |

### FX-Returns (`bus.ret`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].ret.reverb` | Return Reverb | 0 | 0 … 10 | = | 0.1 |  |  | `fx.reverb` | `Bus[].ReturnReverb` |
| `bus[].ret.delay` | Return Delay | 0 | 0 … 10 | = | 0.1 |  |  | `fx.delay` | `Bus[].ReturnDelay` |
| `bus[].ret.fx1` | Return FX1 | 0 | 0 … 10 | = | 0.1 |  |  | `fx.external` | `Bus[].ReturnFx1` |
| `bus[].ret.fx2` | Return FX2 | 0 | 0 … 10 | = | 0.1 |  |  | `fx.external` | `Bus[].ReturnFx2` |

### Master-EQ (`bus.eq`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].eq.on` | EQ an | aus | an/aus | = |  |  |  | `bus.eq` |  |
| `bus[].eq.ab` | A/B-Speicher | `a` | `a` · `b` | = |  |  |  | `bus.eq` |  |

### Master-EQ (`bus.eq.ch`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].eq.ch[].trim` | Trim | 0 | −24 … 24 | −48 … 48 | 0.1 | dB |  | `bus.eq` |  |
| `bus[].eq.ch[].delay` | Delay | 0 | 0 … 500 | 0 … 10000 | 0.01 | ms |  | `bus.eq` |  |

### Master-EQ (`bus.eq.ch.cell`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].eq.ch[].cell[].on` | Zelle an | an | an/aus | = |  |  |  | `bus.eq` | `Bus[].EQ.channel[].cell[].on` |
| `bus[].eq.ch[].cell[].type` | Filtertyp | `lshelf` · `peak` · `peak` · `peak` · `peak` · `hshelf` (je Index); danach `peak` | `peak` · `lshelf` · `hshelf` · `lp` · `hp` · `notch` · `bp` | = |  |  |  | `bus.eq` |  |
| `bus[].eq.ch[].cell[].slope` | Flanke (Tief-/Hochpass)<br><sub>Original: Weichen bis 36 dB/Okt</sub> | `12` | `12` · `24` · `36` · `48` | = |  |  |  | `bus.eq` |  |
| `bus[].eq.ch[].cell[].freq` | Frequenz **A** | 80 · 250 · 800 · 2500 · 6000 · 12000 (je Index); danach 1000 | 20 … 20000 | 10 … 24000 | 1 (log) | Hz |  | `bus.eq` | `Bus[].EQ.channel[].cell[].f` |
| `bus[].eq.ch[].cell[].gain` | Verstärkung | 0 | −36 … 18 | −48 … 24 | 0.1 | dB |  | `bus.eq` | `Bus[].EQ.channel[].cell[].gain` |
| `bus[].eq.ch[].cell[].q` | Güte (Q) **A** | 1 · 1.41 · 1.41 · 1.41 · 1.41 · 1 (je Index); danach 1.41 | 1 … 100 | 0.1 … 100 | 0.01 (log) |  |  | `bus.eq` | `Bus[].EQ.channel[].cell[].q` |

### Bass-Shaker (`bus.shaker`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].shaker.lowpass` | Tiefpass | 80 | 20 … 120 | 10 … 500 | 1 (log) | Hz |  | `bus.shaker`<br>App Bass-Shaker |  |
| `bus[].shaker.slope` | Flanke | `24` | `12` · `24` · `48` | = |  |  |  | `bus.shaker`<br>App Bass-Shaker |  |
| `bus[].shaker.comp` | Kompressor | 3 | 0 … 10 | = | 0.1 |  |  | `bus.shaker`<br>App Bass-Shaker |  |
| `bus[].shaker.delay` | Delay-Ausgleich | 0 | 0 … 200 | 0 … 2000 | 0.1 | ms |  | `bus.shaker`<br>App Bass-Shaker |  |

### Crossfeed (`bus.crossfeed`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].crossfeed.level` | Stärke | 30 | 0 … 100 | = | 1 | % |  | `bus.crossfeed`<br>App Kopfhörer |  |
| `bus[].crossfeed.cutoff` | Grenzfrequenz | 700 | 200 … 2000 | = | 10 (log) | Hz |  | `bus.crossfeed`<br>App Kopfhörer |  |

### HRTF-Surround (`bus.hrtf`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].hrtf.sofa` | SOFA-Datei (leer = eingebaut) | leer | Datei/Ordner | = |  |  |  | `bus.hrtf`<br>App Kopfhörer |  |
| `bus[].hrtf.room` | Raumanteil | 20 | 0 … 100 | = | 1 | % |  | `bus.hrtf`<br>App Kopfhörer |  |

### AutoEQ (`bus.autoeq`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].autoeq.file` | AutoEQ-/Equalizer-APO-Datei | leer | Datei/Ordner | = |  |  |  | `bus.autoeq`<br>App Kopfhörer |  |
| `bus[].autoeq.preamp` | Vorverstärkung | 0 | −24 … 6 | = | 0.1 | dB |  | `bus.autoeq`<br>App Kopfhörer |  |

### Lautheits-Normalisierung (`bus.loudnorm`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `bus[].loudnorm.target` | Ziel | −16 | −36 … −6 | = | 0.5 | LUFS |  | `strip.loudnorm`<br>App Lautheit (LUFS) |  |
| `bus[].loudnorm.max_gain` | Max. Anhebung | 12 | 0 … 24 | = | 0.5 | dB |  | `strip.loudnorm`<br>App Lautheit (LUFS) |  |

## Virtuelles Mixer-Gerät (VAIO) (`vaio`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vaio[].direction` | Richtung | `input` · `input` · `input` · `output` · `output` · `output` (je Index); danach `input` | `input` · `output` | = |  |  | device |  |  |
| `vaio[].enabled` | Aktiv | an | an/aus | = |  |  | device |  |  |
| `vaio[].name` | Anzeigename | „KlangWerk In 1“ · „KlangWerk In 2“ · „KlangWerk In 3“ · „KlangWerk B1“ · „KlangWerk B2“ · „KlangWerk B3“ (je Index); danach „KlangWerk {n}“ | Text | = |  |  | device |  |  |
| `vaio[].icon` | Symbol | leer | Text | = |  |  | device |  |  |
| `vaio[].channels` | Kanäle | 8 | 1 … 8 | 1 … 64 | 1 | ch | device |  |  |
| `vaio[].bits` | Bit-Tiefe **A** | `24` | `16` · `24` · `32f` | = |  |  | device |  |  |
| `vaio[].sr_min` | Kleinste Samplerate | 8000 | 8000 … 192000 | 8000 … 768000 | 1 | Hz | device |  |  |
| `vaio[].sr_max` | Größte Samplerate | 192000 | 8000 … 192000 | 8000 … 768000 | 1 | Hz | device |  |  |
| `vaio[].max_latency` | Max-Latenz | 7168 | 512 … 32768 | 64 … 65536 | 1 | samples | device |  |  |
| `vaio[].loopback` | Loopback **A** | an | an/aus | = |  |  |  |  |  |
| `vaio[].volume_control` | Windows-Lautstärkeregelung | aus | an/aus | = |  |  | device |  |  |
| `vaio[].asio_clients` | Gleichzeitige ASIO-Clients | 4 | 1 … 4 | 1 … 32 | 1 |  |  | `drv.virtual_asio` |  |

## Extra-Kabel (`cable`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `cable[].enabled` | Aktiv | an | an/aus | = |  |  | device | `drv.cables` |  |
| `cable[].name` | Name | „Cable“ · „Cable A“ · „Cable B“ · „Cable C“ · „Cable D“ (je Index); danach „Cable {n}“ | Text | = |  |  | device | `drv.cables` |  |
| `cable[].internal_sr` | Interne Samplerate | 48000 | 44100 … 192000 | 8000 … 768000 | 1 | Hz | device | `drv.cables` |  |
| `cable[].io_sr_min` | I/O-Samplerate min. | 8000 | 8000 … 192000 | 8000 … 768000 | 1 | Hz | device | `drv.cables` |  |
| `cable[].io_sr_max` | I/O-Samplerate max. | 192000 | 8000 … 192000 | 8000 … 768000 | 1 | Hz | device | `drv.cables` |  |
| `cable[].max_latency` | Max-Latenz<br><sub>Regel: ≥ 3 × größter Puffer, sonst Warnung mit Vorschlag</sub> | 7168 | 512 … 32768 | 64 … 65536 | 1 | samples |  | `drv.cables` |  |
| `cable[].speaker_pin` | Pin ‚Speaker‘ | an | an/aus | = |  |  | device | `drv.cables` |  |
| `cable[].speaker_channels` | Kanäle ‚Speaker‘ | 8 | 1 … 8 | 1 … 32 | 1 | ch | device | `drv.cables` |  |
| `cable[].line_pin` | Pin ‚Line‘ | an | an/aus | = |  |  | device | `drv.cables` |  |
| `cable[].line_channels` | Kanäle ‚Line‘ | 16 | 1 … 16 | 1 … 64 | 1 | ch | device | `drv.cables` |  |
| `cable[].bits` | Bit-Tiefe (Standardformat) **A** | `24` | `16` · `24` · `32f` | = |  |  | device | `drv.cables` |  |
| `cable[].resampler` | Resampler | `good` | `fast` · `good` · `best` · `off` | = |  |  |  | `drv.cables` |  |
| `cable[].volume_control` | Windows-Lautstärkeregelung | aus | an/aus | = |  |  | device | `drv.cables` |  |
| `cable[].loopback` | Loopback **A** | an | an/aus | = |  |  |  | `drv.cables` |  |

## Hi-Fi-Kabel (`hifi`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `hifi[].enabled` | Aktiv | an | an/aus | = |  |  | device | `drv.hifi` |  |
| `hifi[].name` | Name | „Hi-Fi Cable“ (je Index); danach „Hi-Fi Cable {n}“ | Text | = |  |  | device | `drv.hifi` |  |
| `hifi[].sr_min` | Kleinste Samplerate | 8000 | 8000 … 384000 | 8000 … 768000 | 1 | Hz | device | `drv.hifi` |  |
| `hifi[].sr_max` | Größte Samplerate | 384000 | 8000 … 384000 | 8000 … 768000 | 1 | Hz | device | `drv.hifi` |  |
| `hifi[].bits` | Bit-Tiefe (Standardformat) **A** | `24` | `16` · `24` · `32f` | = |  |  | device | `drv.hifi` |  |
| `hifi[].channels` | Max. Kanäle | 8 | 1 … 8 | 1 … 32 | 1 | ch | device | `drv.hifi` |  |
| `hifi[].max_latency` | Max-Latenz **A** | 7168 | 512 … 32768 | 64 … 65536 | 1 | samples |  | `drv.hifi` |  |
| `hifi[].volume_control` | Windows-Lautstärkeregelung | aus | an/aus | = |  |  | device | `drv.hifi` |  |

### ASIO-Bridge (`hifi.bridge`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `hifi[].bridge.on` | Bridge aktiv | aus | an/aus | = |  |  |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |
| `hifi[].bridge.mode` | Modus | `pass` | `pass` · `direct` | = |  |  |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |
| `hifi[].bridge.device` | ASIO-Gerät | leer | Gerät (out) | = |  |  |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |
| `hifi[].bridge.buffer` | ASIO-Puffer | 0 | 32 … 2048; 0 = Treiberwert | 16 … 16384 | 1 | samples |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |
| `hifi[].bridge.first_out` | Erster ASIO-Ausgang | 0 | 0 … 63 | 0 … 511 | 1 | ch |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |
| `hifi[].bridge.follow_sr` | Samplerate vom Kabeleingang übernehmen | an | an/aus | = |  |  |  | `drv.asio_bridge`<br>App ASIO-Bridge |  |

## fx (`fx`)

### Reverb (`fx.reverb`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.reverb.on` | Reverb an | an | an/aus | = |  |  |  | `fx.reverb` |  |
| `fx.reverb.ab` | A/B-Speicher | `a` | `a` · `b` | = |  |  |  | `fx.reverb` |  |
| `fx.reverb.bypass` | Bypass | aus | an/aus | = |  |  |  | `fx.reverb` |  |
| `fx.reverb.preset` | Preset (10 × 3) | 1 | 1 … 30 | = | 1 |  |  | `fx.reverb` |  |
| `fx.reverb.drywet` | Dry/Wet | 100 | 0 … 100 | = | 1 | % |  | `fx.reverb` |  |
| `fx.reverb.predelay` | Pre-Delay **A** | 20 | 0 … 1000 | 0 … 2000 | 1 (sqrt) | ms |  | `fx.reverb` |  |
| `fx.reverb.early` | Early Reflections **A** | 50 | 0 … 100 | = | 1 | % |  | `fx.reverb` |  |
| `fx.reverb.decay` | Decay | 100 | 50 … 200 | 10 … 400 | 1 | % |  | `fx.reverb` |  |
| `fx.reverb.eq_low` | EQ Tiefen | 0 | −12 … 12 | = | 0.1 | dB |  | `fx.reverb` |  |
| `fx.reverb.eq_mid` | EQ Mitten | 0 | −12 … 12 | = | 0.1 | dB |  | `fx.reverb` |  |
| `fx.reverb.eq_high` | EQ Höhen | 0 | −12 … 12 | = | 0.1 | dB |  | `fx.reverb` |  |

### MultiTap-Delay (`fx.delay`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.delay.on` | Delay an | an | an/aus | = |  |  |  | `fx.delay` |  |
| `fx.delay.ab` | A/B-Speicher | `a` | `a` · `b` | = |  |  |  | `fx.delay` |  |
| `fx.delay.mode` | Effekt im Delay-Platz | `multitap` | `multitap` · `mbcomp` | = |  |  |  | `fx.delay` |  |
| `fx.delay.feedback` | Feedback **A** | 30 | 0 … 100 | 0 … 110 | 1 | % |  | `fx.delay` |  |
| `fx.delay.predelay` | Pre-Delay | 0 | 0 … 1000 | 0 … 4000 | 1 | ms |  | `fx.delay` |  |
| `fx.delay.sync` | Zeitbasis | `free` | `free` · `tempo` | = |  |  |  | `fx.delay` |  |
| `fx.delay.tempo` | Tempo | 120 | 20 … 300 | = | 0.1 | bpm |  | `fx.delay` |  |
| `fx.delay.note` | Notenwert | `1/4` | `1/1` · `1/2` · `1/4` · `1/8` · `1/16` · `1/4T` · `1/8T` · `1/4D` · `1/8D` | = |  |  |  | `fx.delay` |  |

### MultiTap-Delay (`fx.delay.tap`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.delay.tap[].on` | Tap an | an · an · aus · aus · aus · aus · aus · aus (je Index); danach aus | an/aus | = |  |  |  | `fx.delay` |  |
| `fx.delay.tap[].time` | Zeit **A** | 250 · 500 · 750 · 1000 · 1250 · 1500 · 1750 · 2000 (je Index); danach 500 | 0 … 2000 | 0 … 8000 | 0.1 | ms |  | `fx.delay` |  |
| `fx.delay.tap[].gain` | Pegel **A** | −6 · −12 · −18 · −24 · −30 · −36 · −42 · −48 (je Index); danach −24 | −60 … 6 | = | 0.1 | dB |  | `fx.delay` |  |
| `fx.delay.tap[].pan` | Pan | −0.5 · 0.5 · −0.5 · 0.5 · −0.5 · 0.5 · −0.5 · 0.5 (je Index); danach 0 | −1 … 1 | = | 0.01 |  |  | `fx.delay` |  |
| `fx.delay.tap[].lpf` | Tiefpass | 20000 | 200 … 20000 | = | 1 (log) | Hz |  | `fx.delay` |  |
| `fx.delay.tap[].hpf` | Hochpass | 20 | 20 … 5000 | = | 1 (log) | Hz |  | `fx.delay` |  |

### Multiband-Kompressor (`fx.mbcomp`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.mbcomp.link` | Link-Modus | `none` | `none` · `adjacent` · `all` | = |  |  |  | `fx.mbcomp` |  |

### Multiband-Kompressor (`fx.mbcomp.xover`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.mbcomp.xover[].freq` | Übergangsfrequenz | 120 · 500 · 2000 · 8000 (je Index) | 40 … 16000 | = | 1 (log) | Hz |  | `fx.mbcomp` |  |

### Multiband-Kompressor (`fx.mbcomp.band`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.mbcomp.band[].gain_in` | Gain In | 0 | −24 … 24 | = | 0.1 | dB |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].threshold` | Threshold | −20 | −60 … 0 | = | 0.1 | dB |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].ratio` | Ratio | 2 | 1 … 20 | = | 0.1 (log) | x |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].attack` | Attack | 10 | 0.1 … 200 | = | 0.1 (log) | ms |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].release` | Release | 100 | 5 … 2000 | = | 1 (log) | ms |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].knee` | Knee | 0.5 | 0 … 1 | = | 0.01 |  |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].gain_out` | Gain Out | 0 | −24 … 24 | = | 0.1 | dB |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].limit` | Limit | 0 | −24 … 0 | = | 0.1 | dB |  | `fx.mbcomp` |  |
| `fx.mbcomp.band[].distortion` | Distortion | 0 | 0 … 100 | = | 1 | % |  | `fx.mbcomp` |  |

### Externe Effekte (`fx.ext.slot`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `fx.ext.slot[].send_device` | Send-Gerät | leer | Gerät (out) | = |  |  |  | `fx.external` |  |
| `fx.ext.slot[].send_first` | Erster Send-Kanal | 0 | 0 … 63 | 0 … 511 | 1 | ch |  | `fx.external` |  |
| `fx.ext.slot[].return_device` | Return-Gerät | leer | Gerät (in) | = |  |  |  | `fx.external` |  |
| `fx.ext.slot[].return_first` | Erster Return-Kanal | 0 | 0 … 63 | 0 … 511 | 1 | ch |  | `fx.external` |  |
| `fx.ext.slot[].channels` | Kanäle | 2 | 1 … 8 | 1 … 64 | 1 | ch |  | `fx.external` |  |
| `fx.ext.slot[].latency_comp` | Latenzausgleich | 0 | 0 … 100 | 0 … 1000 | 0.01 | ms |  | `fx.external` |  |

## Recorder / Player (`recorder`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `recorder.format` | Format **A** | `wav` | `wav` · `bwf` · `aiff` · `mp3` · `flac` | = |  |  |  | `rec.recorder` |  |
| `recorder.bits` | Bit-Tiefe **A** | `24` | `16` · `24` · `32f` | = |  |  |  | `rec.recorder` |  |
| `recorder.sr` | Samplerate | 0 | 8000 … 192000; 0 = wie Engine | 8000 … 768000 | 1 | Hz |  | `rec.recorder` |  |
| `recorder.channels` | Kanäle | 2 | 1 … 8 | 1 … 64 | 1 | ch |  | `rec.recorder` | `Recorder.Channel` |
| `recorder.mp3_kbps` | MP3-Bitrate **A** | 192 | 32 … 320 | = | 1 | kbps |  | `rec.recorder` | `Recorder.kbps` |
| `recorder.source` | Quelle | `bus` | `bus` · `strips` · `composite` | = |  |  |  | `rec.recorder` |  |
| `recorder.bus` | Quell-Bus (Index) | 0 | 0 … 63 | = | 1 |  |  | `rec.recorder` |  |
| `recorder.arm[]` | Eingang scharf | aus | an/aus | = |  |  |  | `rec.recorder` | `Recorder.ArmStrip[]` |
| `recorder.multitrack` | Mehrspur | aus | an/aus | = |  |  |  | `rec.recorder` | `Recorder.mode.MultiTrack` |
| `recorder.prerec` | Pre-Recording | aus | an/aus | = |  |  |  | `rec.prerecord` |  |
| `recorder.prerec_s` | Pre-Recording-Dauer | 20 | 10 … 60 | 1 … 3600 | 1 | s |  | `rec.prerecord` |  |
| `recorder.stop_after_s` | Stopp nach | 0 | 1 … 86400; 0 = aus | = | 1 | s |  | `rec.recorder` |  |
| `recorder.folder` | Zielordner<br><sub>leer = Dokumente\KlangWerk\Aufnahmen</sub> | leer | Datei/Ordner | = |  |  |  | `rec.recorder` |  |
| `recorder.pattern` | Dateiname-Schema | „KlangWerk_{datum}_{zeit}“ | Text | = |  |  |  | `rec.recorder` |  |
| `recorder.play_on_load` | Abspielen nach Laden | aus | an/aus | = |  |  |  | `rec.player` | `Recorder.mode.PlayOnLoad` |
| `recorder.loop` | Schleife | aus | an/aus | = |  |  |  | `rec.player` | `Recorder.mode.Loop` |
| `recorder.play_gain` | Wiedergabe-Pegel | 0 | −60 … 12 | −144 … 24 | 0.1 (fader) | dB |  | `rec.player` | `Recorder.Gain` |
| `recorder.play_route[]` | Wiedergabe auf Bus | an · aus · aus · aus · aus · aus · aus · aus (je Index); danach aus | an/aus | = |  |  |  | `rec.player` | `Recorder.A1`<br>`Recorder.A2`<br>`Recorder.A3`<br>`Recorder.A4`<br>`Recorder.A5`<br>`Recorder.B1`<br>`Recorder.B2`<br>`Recorder.B3` |

## Replay-Puffer (`replay`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `replay.length_s` | Länge | 120 | 30 … 600 | 5 … 7200 | 5 | s |  | `rec.replay`<br>App Replay-Puffer |  |
| `replay.format` | Format | `flac` | `wav` · `flac` · `mp3` | = |  |  |  | `rec.replay`<br>App Replay-Puffer |  |
| `replay.buses[]` | Bus mitschneiden | aus | an/aus | = |  |  |  | `rec.replay`<br>App Replay-Puffer |  |

## Netzwerk (VBAN) (`vban`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.enable` | VBAN aktiv | aus | an/aus | = |  |  |  | `net.vban` |  |

### Eingangsstreams (`vban.in`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.in[].on` | Aktiv | aus | an/aus | = |  |  |  | `net.vban_audio` | `vban.instream[].on` |
| `vban.in[].name` | Streamname | „Stream{n}“ (n = Nummer) | Text | = |  |  |  | `net.vban_audio` | `vban.instream[].name` |
| `vban.in[].ip` | Quell-IP<br><sub>leer = jede Quelle</sub> | leer | Text | = |  |  |  | `net.vban_audio` | `vban.instream[].ip` |
| `vban.in[].port` | UDP-Port | 6980 | 1024 … 65535 | 1 … 65535 | 1 |  |  | `net.vban_audio` | `vban.instream[].port` |
| `vban.in[].route` | Ziel-Kanal (Index) | 0 · 1 · 2 · 3 · 4 · 5 · 6 · 7 (je Index); danach 0 | 0 … 63 | 0 … 511 | 1 |  |  | `net.vban_audio` | `vban.instream[].route` |
| `vban.in[].quality` | Netzqualität | `0` | `0` · `1` · `2` · `3` · `4` | = |  |  |  | `net.vban_audio` | `vban.instream[].quality` |
| `vban.in[].jitter` | Jitter-Puffer | 0 | 1 … 500; 0 = aus Netzqualität | 1 … 5000 | 1 | ms |  | `net.vban_audio` |  |

### Ausgangsstreams (`vban.out`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.out[].on` | Aktiv | aus | an/aus | = |  |  |  | `net.vban_audio` | `vban.outstream[].on` |
| `vban.out[].name` | Streamname | „Stream{n}“ (n = Nummer) | Text | = |  |  |  | `net.vban_audio` | `vban.outstream[].name` |
| `vban.out[].ip` | Ziel-IP oder Hostname | leer | Text | = |  |  |  | `net.vban_audio` | `vban.outstream[].ip` |
| `vban.out[].port` | UDP-Port | 6980 | 1024 … 65535 | 1 … 65535 | 1 |  |  | `net.vban_audio` | `vban.outstream[].port` |
| `vban.out[].sr` | Samplerate<br><sub>nur Werte der VBAN-Ratentabelle</sub> | 48000 | nur: 6000, 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000, 88200, 96000, 128000, 176400, 192000, 256000, 352800, 384000, 512000, 705600 | 6000 … 705600 | 1 | Hz |  | `net.vban_audio` | `vban.outstream[].sr` |
| `vban.out[].channels` | Kanäle | 2 | 1 … 8 | 1 … 256 | 1 | ch |  | `net.vban_audio` | `vban.outstream[].channel` |
| `vban.out[].bits` | Format **A** | `16` | `16` · `24` · `32f` | = |  |  |  | `net.vban_audio` |  |
| `vban.out[].quality` | Netzqualität | `0` | `0` · `1` · `2` · `3` · `4` | = |  |  |  | `net.vban_audio` | `vban.outstream[].quality` |
| `vban.out[].route` | Quell-Bus (Index) | 0 · 1 · 2 · 3 · 4 · 5 · 6 · 7 (je Index); danach 0 | 0 … 63 | 0 … 511 | 1 |  |  | `net.vban_audio` | `vban.outstream[].route` |

### VBAN-Text (`vban.text`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.text.on` | Befehle annehmen | aus | an/aus | = |  |  |  | `net.vban_text` |  |
| `vban.text.stream` | Streamname | „Command1“ | Text | = |  |  |  | `net.vban_text` |  |
| `vban.text.allow_ips` | Erlaubte IP-Adressen<br><sub>leer = keine (sicherer Standard)</sub> | leer | Text | = |  |  |  | `net.vban_text` |  |

### VBAN-MIDI (`vban.midi`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.midi.on` | Aktiv | aus | an/aus | = |  |  |  | `net.vban_midi` |  |
| `vban.midi.stream` | Streamname | „MIDI1“ | Text | = |  |  |  | `net.vban_midi` |  |
| `vban.midi.ip` | Ziel-IP | leer | Text | = |  |  |  | `net.vban_midi` |  |

### VBAN-Serial (`vban.serial`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.serial.on` | Aktiv | aus | an/aus | = |  |  |  | `net.vban_serial` |  |
| `vban.serial.com` | COM-Port | leer | Text | = |  |  |  | `net.vban_serial` |  |
| `vban.serial.baud` | Baudrate | 9600 | 300 … 921600 | = | 1 |  |  | `net.vban_serial` |  |
| `vban.serial.stream` | Streamname | „Serial1“ | Text | = |  |  |  | `net.vban_serial` |  |
| `vban.serial.ip` | Ziel-IP | leer | Text | = |  |  |  | `net.vban_serial` |  |

### VBAN-Video (`vban.video`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `vban.video.on` | Aktiv | aus | an/aus | = |  |  |  | `net.vban_video`<br>App VBAN-Video |  |
| `vban.video.fps` | Bildrate **A** | 10 | 1 … 30 | 1 … 60 | 1 | fps |  | `net.vban_video`<br>App VBAN-Video |  |
| `vban.video.format` | Bildformat **A** | `jpg` | `png` · `jpg` | = |  |  |  | `net.vban_video`<br>App VBAN-Video |  |
| `vban.video.quality` | JPG-Qualität **A** | 75 | 1 … 100 | = | 1 | % |  | `net.vban_video`<br>App VBAN-Video |  |
| `vban.video.stream` | Streamname | „Video1“ | Text | = |  |  |  | `net.vban_video`<br>App VBAN-Video |  |
| `vban.video.ip` | Ziel-IP | leer | Text | = |  |  |  | `net.vban_video`<br>App VBAN-Video |  |

## MIDI-Mapping (`midi`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `midi.in_device` | MIDI-Eingang | leer | Text | = |  |  |  | `ctl.midi` |  |
| `midi.out_device` | MIDI-Ausgang (Feedback) | leer | Text | = |  |  |  | `ctl.midi` |  |
| `midi.feedback` | Feedback-Modus **A** | `single` | `off` · `single` · `double` | = |  |  |  | `ctl.midi` |  |
| `midi.fb_on` | Feedback-Wert an | 127 | 0 … 127 | = | 1 |  |  | `ctl.midi` |  |
| `midi.fb_off` | Feedback-Wert aus | 0 | 0 … 127 | = | 1 |  |  | `ctl.midi` |  |
| `midi.learn_timeout` | Learn-Zeitlimit | 10 | 2 … 60 | = | 1 | s |  | `ctl.midi` |  |

## Macro-Buttons (`macro`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `macro.buttons` | Anzahl Knöpfe **A** | 4 | 4 … 80 | 1 … 1024 | 1 |  |  | `ctl.macro`<br>App Macro-Buttons |  |
| `macro.columns` | Spalten | 4 | 1 … 16 | 1 … 64 | 1 |  |  | `ctl.macro`<br>App Macro-Buttons |  |
| `macro.midi_out1` | MIDI-Ausgang 1 | leer | Text | = |  |  |  | `ctl.macro`<br>App Macro-Buttons |  |
| `macro.midi_out2` | MIDI-Ausgang 2 | leer | Text | = |  |  |  | `ctl.macro`<br>App Macro-Buttons |  |
| `macro.gamepads` | XInput-Gamepads | 4 | 0 … 4 | = | 1 |  |  | `ctl.gamepad`<br>App Macro-Buttons |  |
| `macro.trigger_hold` | Audio-Trigger Haltezeit | 200 | 0 … 5000 | = | 10 | ms |  | `ctl.audio_trigger`<br>App Macro-Buttons |  |
| `macro.dmx_port` | DMX: COM-Port | leer | Text | = |  |  |  | `ctl.dmx`<br>App Macro-Buttons |  |
| `macro.dmx_proto` | DMX: Protokoll | `enttec_pro` | `enttec_pro` · `open_dmx` | = |  |  |  | `ctl.dmx`<br>App Macro-Buttons |  |

## Windows-Lautstärketasten (`volkeys`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `volkeys.on` | Tasten an Bus koppeln | aus | an/aus | = |  |  |  | `ctl.volume_keys` |  |
| `volkeys.bus` | Bus (Index) | 0 | 0 … 63 | = | 1 |  |  | `ctl.volume_keys` |  |
| `volkeys.step` | Schritt pro Tastendruck | 2 | 0.5 … 6 | = | 0.5 | dB |  | `ctl.volume_keys` |  |

## Fernsteuerung (`remote`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `remote.pipe` | Named Pipe (lokal) | an | an/aus | = |  |  |  | `ctl.remote_api` |  |
| `remote.ws` | WebSocket (lokal) | aus | an/aus | = |  |  |  | `ctl.remote_api` |  |
| `remote.ws_port` | WebSocket-Port | 38610 | 1024 … 65535 | = | 1 |  |  | `ctl.remote_api` |  |
| `remote.cb_deadline` | Audio-Callback-Frist (Anteil des Zyklus) | 50 | 10 … 90 | = | 5 | % |  | `ctl.remote_api` |  |

### Web-Fernsteuerung (`remote.web`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `remote.web.on` | Aktiv | aus | an/aus | = |  |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |
| `remote.web.port` | HTTP-Port | 38611 | 1024 … 65535 | = | 1 |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |
| `remote.web.bind` | Erreichbar aus | `localhost` | `localhost` · `lan` | = |  |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |
| `remote.web.pin_digits` | PIN-Stellen | 6 | 4 … 10 | = | 1 |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |
| `remote.web.tls` | TLS (selbstsigniert) | aus | an/aus | = |  |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |
| `remote.web.token_days` | Gültigkeit Geräte-Token (Tage) | 90 | 1 … 3650 | = | 1 |  |  | `net.web_remote`<br>App Web-Fernsteuerung |  |

### MQTT (`remote.mqtt`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `remote.mqtt.on` | Aktiv | aus | an/aus | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.host` | Broker | leer | Text | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.port` | Port | 1883 | 1 … 65535 | = | 1 |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.tls` | TLS | aus | an/aus | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.user` | Benutzer | leer | Text | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.topic` | Themen-Präfix | „klangwerk“ | Text | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |
| `remote.mqtt.ha_discovery` | Home-Assistant-Discovery | an | an/aus | = |  |  |  | `net.mqtt`<br>App MQTT / Home Assistant |  |

## Szenen (`scene`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `scene.fade_ms` | Überblendzeit | 500 | 0 … 10000 | 0 … 120000 | 10 | ms |  | `cmf.scenes`<br>App Szenen |  |
| `scene.store_features` | Funktionsschalter mitspeichern | aus | an/aus | = |  |  |  | `cmf.scenes`<br>App Szenen |  |

## Updates (`update`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `update.repo` | GitHub-Repository | „Kuschel-code/KlangWerk“ | Text | = |  |  |  | `upd.auto` |  |
| `update.channel` | Kanal | `stable` | `stable` · `beta` · `nightly` | = |  |  |  | `upd.channel` |  |
| `update.mode` | Modus | `download` | `auto` · `download` · `notify` · `off` | = |  |  |  | `upd.auto` |  |
| `update.interval_h` | Prüfintervall | 6 | 1 … 168 | 1 … 720 | 1 | h |  | `upd.auto` |  |
| `update.skip` | Übersprungene Version | leer | Text | = |  |  |  | `upd.auto` |  |
| `update.wifi_only` | Nur über WLAN/LAN ohne Volumentarif | aus | an/aus | = |  |  |  | `upd.auto` |  |
| `update.window` | Zeitfenster<br><sub>z. B. "02:00-05:00"; leer = jederzeit</sub> | leer | Text | = |  |  |  | `upd.auto` |  |
| `update.proxy` | Proxy<br><sub>leer = Windows-Einstellung</sub> | leer | Text | = |  |  |  | `upd.auto` |  |
| `update.restart` | Neustart | `exit` | `now` · `exit` | = |  |  |  | `upd.auto` |  |
| `update.delta` | Delta-Updates | an | an/aus | = |  |  |  | `upd.delta` |  |
| `update.driver` | Treiber aktualisieren | an | an/aus | = |  |  |  | `upd.driver` |  |
| `update.rollback` | Automatischer Rollback | an | an/aus | = |  |  |  | `upd.rollback` |  |
| `update.health_s` | Gesund nach | 30 | 10 … 300 | = | 5 | s |  | `upd.rollback` |  |
| `update.max_attempts` | Startversuche | 2 | 1 … 5 | = | 1 |  |  | `upd.rollback` |  |

## Analyse (`analysis`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `analysis.fft_size` | FFT-Größe | 4096 | nur: 512, 1024, 2048, 4096, 8192, 16384, 32768 | = | 1 |  |  | `ui.spectrum`<br>App Analyse |  |
| `analysis.spectrum_avg` | Spektrum-Mittelung | 200 | 0 … 2000 | = | 10 | ms |  | `ui.spectrum`<br>App Analyse |  |
| `analysis.spectrogram_s` | Spektrogramm-Länge | 10 | 2 … 60 | = | 1 | s |  | `ui.spectrogram`<br>App Analyse |  |
| `analysis.lufs_target` | Ziel-Markierung | −23 | −36 … −6 | = | 0.5 | LUFS |  | `ui.loudness`<br>App Lautheit (LUFS) |  |
| `analysis.true_peak` | True-Peak messen | an | an/aus | = |  |  |  | `ui.loudness`<br>App Lautheit (LUFS) |  |

## Diagnose (`diag`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `diag.dropouts` | Aussetzer protokollieren | an | an/aus | = |  |  |  | `cmf.diagnostics` |  |
| `diag.level` | Protokoll-Stufe | `info` | `error` · `warn` · `info` · `debug` | = |  |  |  | `cmf.diagnostics` |  |
| `diag.keep_days` | Aufbewahrung (Tage) | 14 | 1 … 365 | = | 1 |  |  | `cmf.diagnostics` |  |
| `diag.dpc_etw` | DPC-Latenz messen (Admin) | aus | an/aus | = |  |  |  | `cmf.diagnostics` |  |

## Undo/Redo (`undo`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `undo.depth` | Schritte | 200 | 10 … 10000 | = | 10 |  |  | `cmf.undo` |  |

## Geräte-Wiedererkennung (`devices`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `devices.auto_bind` | Automatisch verbinden ab Übereinstimmung | 80 | 50 … 100 | = | 1 | % |  | `cmf.device_recognition` |  |

## Gruppe (`group`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `group[].kind` | Art | `folder` | `folder` · `link` · `vca` · `submix` | = |  |  |  |  |  |
| `group[].name` | Name | leer | Text | = |  |  |  |  |  |
| `group[].color` | Farbe | leer | #RRGGBB | = |  |  |  |  |  |
| `group[].collapsed` | Eingeklappt | aus | an/aus | = |  |  |  | `grp.folder` |  |
| `group[].link_mode` | Link-Modus | `relative` | `relative` · `absolute` | = |  |  |  | `grp.link` |  |
| `group[].link_scope` | Link umfasst | `level` | `level` · `all` | = |  |  |  | `grp.link` |  |
| `group[].gain` | Gruppenfader | 0 | −60 … 12 | −144 … 48 | 0.1 (fader) | dB |  | `grp.vca` |  |
| `group[].mute` | Gruppen-Mute | aus | an/aus | = |  |  |  |  |  |
| `group[].solo` | Gruppen-Solo | aus | an/aus | = |  |  |  |  |  |

## Soundboard (`soundboard`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `soundboard.pages` | Seiten | 1 | 1 … 16 | 1 … 64 | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.pads` | Pads pro Seite | 16 | 1 … 64 | = | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.columns` | Spalten | 4 | 1 … 16 | = | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.current_page` | Aktive Seite (Index) | 0 | 0 … 15 | 0 … 63 | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.gain` | Gesamtpegel | 0 | −60 … 12 | −144 … 24 | 0.1 / 0.01 (fader) | dB |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.voices` | Gleichzeitige Sounds | 8 | 1 … 32 | 1 … 256 | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.voice_steal` | Wenn alle belegt | `oldest` | `oldest` · `ignore` | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.normalize` | Pegel angleichen<br><sub>beim Laden gemessen; die Datei bleibt unverändert</sub> | `lufs` | `off` · `peak` · `lufs` | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.target_lufs` | Ziel-Lautheit | −20 | −36 … −6 | = | 0.5 | LUFS |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.target_peak` | Ziel-Spitzenpegel | −3 | −24 … 0 | = | 0.5 | dB |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.preload_s` | Im Speicher halten bis<br><sub>längere Dateien werden von der Platte gestreamt</sub> | 60 | 5 … 600 | 1 … 3600 | 1 | s |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.copy_files` | Dateien in die Bibliothek kopieren | an | an/aus | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.library` | Bibliotheksordner<br><sub>leer = Dokumente\KlangWerk\Soundboard</sub> | leer | Datei/Ordner | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.cue_bus` | Abhör-Bus (Index)<br><sub>0 = A1</sub> | 0 | 0 … 63 | 0 … 511 | 1 |  |  | `rec.soundboard_cue`<br>App Soundboard |  |
| `soundboard.rec_source` | Aufnahmequelle<br><sub>Kanal oder Bus, z. B. "strip[3]" oder "bus[5]"</sub> | „strip[0]“ | Text | = |  |  |  | `rec.soundboard_rec`<br>App Soundboard |  |
| `soundboard.rec_preroll_s` | Vorlauf<br><sub>so viele Sekunden vor dem Druck kommen mit aufs Pad</sub> | 0 | 0 … 30 | 0 … 300 | 1 | s |  | `rec.soundboard_rec`<br>App Soundboard |  |
| `soundboard.rec_max_s` | Max. Länge | 30 | 1 … 600 | 1 … 3600 | 1 | s |  | `rec.soundboard_rec`<br>App Soundboard |  |
| `soundboard.rec_trim` | Stille am Anfang und Ende entfernen | an | an/aus | = |  |  |  | `rec.soundboard_rec`<br>App Soundboard |  |
| `soundboard.rec_trim_db` | Stille-Schwelle | −50 | −80 … −20 | = | 1 | dB |  | `rec.soundboard_rec`<br>App Soundboard |  |
| `soundboard.rec_format` | Aufnahmeformat | `flac` | `flac` · `wav` | = |  |  |  | `rec.soundboard_rec`<br>App Soundboard |  |

### Seite (`soundboard.page`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `soundboard.page[].name` | Name | „Seite {n}“ (n = Nummer) | Text | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |

### Pad (`soundboard.page.pad`)

| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |
|---|---|---|---|---|---|---|---|---|---|
| `soundboard.page[].pad[].file` | Sounddatei<br><sub>WAV, FLAC, MP3, OGG Vorbis</sub> | leer | Datei/Ordner | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].label` | Beschriftung<br><sub>leer = Dateiname</sub> | leer | Text | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].color` | Farbe | leer | #RRGGBB | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].mode` | Abspielart | `restart` | `restart` · `overlap` · `toggle` · `hold` · `loop` | = |  |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].gain` | Pegel | 0 | −60 … 12 | −144 … 24 | 0.1 / 0.01 (fader) | dB |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].fade_in` | Einblenden | 0 | 0 … 5000 | 0 … 60000 | 10 (sqrt) | ms |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].fade_out` | Ausblenden beim Stoppen | 30 | 0 … 5000 | 0 … 60000 | 10 (sqrt) | ms |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].start_ms` | Startpunkt | 0 | 0 … 600000 | 0 … 86400000 | 10 | ms |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].end_ms` | Endpunkt | 0 | 1 … 600000; 0 = Dateiende | 1 … 86400000 | 10 | ms |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].choke` | Choke-Gruppe<br><sub>Pads einer Gruppe stoppen sich gegenseitig</sub> | 0 | 1 … 16; 0 = keine | 1 … 256 | 1 |  |  | `rec.soundboard`<br>App Soundboard |  |
| `soundboard.page[].pad[].target` | Ziel | `main` | `main` · `cue` | = |  |  |  | `rec.soundboard_cue`<br>App Soundboard |  |
| `soundboard.page[].pad[].hotkey` | Tastenkürzel<br><sub>z. B. "Strg+Alt+1"; Konflikte zeigt die Hotkey-Übersicht</sub> | leer | Text | = |  |  |  | `rec.soundboard_keys`<br>App Soundboard |  |
