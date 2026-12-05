# Abweichungen vom Original und dokumentierte Annahmen

Stand: Phase 1 (2026-12-05). Wird nach jeder Phase fortgeschrieben.
Parameter mit `assume = true` in `model/parameters.toml` gehören zu Abschnitt B.

## A. Bewusste Abweichungen

| Thema | Original | KlangWerk | Grund |
|---|---|---|---|
| Alle Anzahlen, Bereiche, Raten, Puffer | fest | frei (Standard = Original) | Grundprinzip des Auftrags |
| Patch-Insert-Kanäle | Auftrag nennt 22 (Banana-Wert) | Summe der Eingangskanäle; Potato-Layout 5×2 + 3×8 = **34** | 22 passt nicht zum Potato-Layout |
| VBAN-Samplerate „Freiwert“ | Tabellenwerte | nur die 21 Werte der VBAN-Ratentabelle | Der VBAN-Kopf überträgt einen Index, keine freie Rate |
| Externe FX1/FX2 | nur mit ASIO auf A1 | auch WASAPI/KS | Auftrag |
| VAIO auf HW-Eingängen/A-Bussen | Lizenz (VAIO-Extension) | Schalter, Standard aus | Auftrag |
| DirectSound | nicht vorhanden | zusätzliche API, Standard aus | Auftrag (Abschnitt 1) |
| Gate-Bandpass-Breite | fest 1,5 Oktaven | Standard 1,5, im Expertenmodus frei | „alles einstellbar“ |
| 3-Band-EQ-Frequenzen, Karaoke-Grenzen (200/4000 Hz) | fest | Standard wie Original, Expertenmodus frei | „alles einstellbar“ |
| A1-ASIO-Ausgänge | fest die ersten 8 | Startkanal wählbar (Standard 0) | „alles einstellbar“ |
| Engine „als Dienst“ | – | Hintergrundprozess in der Benutzersitzung, kein Session-0-Dienst | ASIO, Plugin-Fenster, Hotkeys, Gamepad, Tray funktionieren in Session 0 nicht (architektur.md 3.1) |
| Remote-DLL | VoicemeeterRemote | eigene DLL, keine namensgleiche Ersatz-DLL | keine VB-Audio-Namen (Auftrag) |
| DIFx | im Auftrag genannt | SetupAPI/newdev + pnputil | DIFx ist von Microsoft abgekündigt |
| Update-Rahmen | Velopack vorgeschlagen | eigener Updater | architektur.md E4 |
| Zusatzfunktionen | Teil des Programms, nur Schalter | Apps auf GitHub, im App-Manager installieren/aktualisieren/einstellen/entfernen | Entscheidung des Auftraggebers (05.12.2026); apps.md |
| Werkzeuge Macro-Buttons, Device-Checker, ASIO-Bridge, Voicemeeter-Import | Teil der jeweiligen Installation | vorinstallierte Apps, getrennt aktualisierbar und entfernbar | Potato-Umfang bleibt ohne Internet vollständig |
| ASIO-Bridge | eigenes Programm im Hi-Fi-Cable-Paket | App mit eigenem Prozess | ein Prozess kann praktisch nur einen ASIO-Treiber laden |
| Soundboard | kein eigenes (Ersatz: Macro-Buttons laden Dateien in den Player) | App `kw.soundboard`: Pads auf eigenem Kanal, Vorhören, Aufnahme direkt aufs Pad, Tastenkürzel je Pad | Wunsch des Auftraggebers (05.12.2026) |
| Eingebaut trotz Zusatzfunktion | – | Samplerate folgen, Kompakt-Ansicht, Geräte-Wiedererkennung, Undo/Redo, Diagnose | hängen zu eng an Engine bzw. Bedienung für eine App |
| Versionsnummer | – | Neubau startet bei 2.0.0-alpha.1 | vermeidet Kollision mit Tags/Releases der alten Version; Releases ohne Manifest ignoriert der Updater |

## B. Annahmen (Verhalten des Originals nicht öffentlich dokumentiert)

| Thema | Annahme | Prüfbar durch |
|---|---|---|
| Swift-Modus | Engine rechnet in Teilblöcken (½ oder ¼ des A1-Puffers) mit eigenem Timer | Vergleichsmessung Latenz/CPU am Original |
| „Loopback“ bei VAIO und Kabeln | ohne laufende Engine verbindet der Treiber Wiedergabe- und Aufnahmeseite direkt, damit Apps weiterlaufen | Verhalten des Originals bei beendetem Voicemeeter |
| M.C-Knopf | auf allen Kanälen verfügbar; Original zeigt ihn nach unserem Kenntnisstand auf virtuellen Kanälen (Auftrag nennt Hardware-Kanäle) | Blick ins Original |
| Bus-Modi Left Only / Right Only | Remote-Namen `Mode.LeftOnly` / `Mode.RightOnly` angenommen | Original 3.x prüfen |
| Koeffizienten der Bus-Modi | Mix Down A/B laut Auftragstext, übrige nach üblicher Downmix-Praxis; im Expertenmodus editierbar | Messung am Original |
| Einzelwerte des Kompressors/Gates (Ratio, Threshold, Attack, Release, Knee, Hold) | Startwerte gesetzt, der Einfach-Knopf steuert ein Makro | Original-Standardwerte ablesen |
| EQ-Zellen | Startfrequenzen 80/250/800/2500/6000/12000 Hz, Q 1,41 (Shelves 1,0); Voicemeeter-Typcodes unbekannt | Voicemeeter-XML-Beispieldatei |
| Limiter-Typ | Standard „gelb“ | Original |
| Bit-Tiefe der Standardformate (VAIO, Kabel, Hi-Fi, Recorder) | 24 bit | Original |
| Recorder-Standard | WAV, 24 bit, MP3 192 kbit/s | Original |
| Fader-Modus | Standard „absolut“ | Original |
| Voice-Modeler Dry/Wet | Standard 100 % | Original |
| Reverb/Delay-Startwerte, Presets „10 × 3“ | eigene Presets, Startwerte gesetzt | Original |
| VBAN-Video | Format nach Spezifikation in Phase 5 prüfen; Startwerte 10 fps, JPG 75 % | VBAN-Spezifikation |
| Macro-Buttons | Start mit 4 Knöpfen | Original |
| Intellipan-Startansicht | Position | Original |

## C. Offene Fragen an den Auftraggeber

1. **Voicemeeter-XML-Beispieldateien** (Potato, möglichst mit vielen geänderten Werten) für den Import und für die EQ-Typcodes.
2. **EV-Zertifikat / Partner-Center-Konto** für die Treibersignierung – vorhanden oder geplant?
3. **Lizenz** des neuen KlangWerk-Repos (beeinflusst z. B. die Wahl ASIO-SDK-Lizenz Steinberg vs. GPLv3).
4. ~~minisign-Release-Schlüssel~~ – erledigt (05.12.2026): erzeugt mit `tools/release/new_signing_key.py`, als GitHub-Secret `MINISIGN_SECRET_KEY` hinterlegt, öffentlicher Schlüssel in `keys/klangwerk-release.pub`. **Offen:** die geheime Schlüsseldatei offline sichern (liegt auf dem Entwicklungsrechner unter `~/.config/klangwerk/`).
5. **Aufteilung eingebaut/App** bestätigen – Vorschlag in [apps-katalog.md](apps-katalog.md).
6. **Apps anderer Herausgeber** später zulassen (eigene Quellen)? Technisch vorgesehen, Standard aus.
