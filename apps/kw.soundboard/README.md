# Soundboard

Pads, die Sounds über einen eigenen Kanal ins Pult spielen. Wohin der Ton geht, entscheidet das normale Routing dieses Kanals – Standard ist A1 (Kopfhörer oder Lautsprecher) und B1 (Stream, Discord, OBS).

## So funktioniert es

- **Eigener Kanal:** Bei der Installation legt die App einen Kanal „Soundboard“ vom Typ Player an. Er hat alles, was jeder Kanal hat – Fader, Mute, EQ, Kompressor, Limiter, Bus-Zuweisung, FX-Sends – und lässt sich verschieben, umbenennen und in Gruppen legen. Mit der Ducking-App kann er Musik absenken oder selbst abgesenkt werden.
- **Pads:** 16 Pads (4 × 4) auf einer Seite; bis 64 Pads je Seite und 16 Seiten (Expertenmodus: 64 Seiten). Jede Seite hat einen Namen, z. B. „Memes“ oder „Musik“.
- **Pro Pad:** Datei, Beschriftung, Farbe, Pegel, Einblenden, Ausblenden beim Stoppen, Start- und Endpunkt, Abspielart, Choke-Gruppe, Ziel, Tastenkürzel.
- **Abspielarten:** einmal, neu starten · einmal, überlagern · Start/Stopp · solange gedrückt · Schleife.
- **Choke-Gruppen:** Pads derselben Gruppe stoppen sich gegenseitig, z. B. damit immer nur eine Musik läuft.
- **Gleichzeitige Sounds:** Standard 8. Sind alle belegt, wird der älteste ausgeblendet (oder der neue ignoriert).
- **Pegel angleichen:** Beim Laden misst die App die Lautheit jeder Datei (EBU R128) und gleicht sie auf −20 LUFS an – wahlweise nach Spitzenpegel oder aus. Die Datei selbst bleibt unverändert.
- **Vorhören:** Ein Pad lässt sich nur auf dem Abhör-Bus (Standard A1) anhören; Stream und Call hören es nicht.
- **Pad aufnehmen:** Nimmt einen Kanal oder Bus direkt auf ein Pad auf (Standard: erster Eingang, FLAC, höchstens 30 s). Mit „Vorlauf“ kommen die Sekunden vor dem Druck mit; Stille am Anfang und Ende wird entfernt.
- **Formate:** WAV, FLAC, MP3, OGG Vorbis. Dateien bis 60 s liegen im Speicher, längere werden von der Platte gestreamt. Laden und Dekodieren laufen nie im Audio-Thread.
- **Bibliothek:** Importierte Dateien werden nach `Dokumente\KlangWerk\Soundboard` kopiert (abschaltbar), damit Pads weiter funktionieren, wenn das Original verschoben wird. Seiten lassen sich als ZIP mit allen Dateien exportieren und importieren.

## Auslösen

- Klick oder Touch auf das Pad (Ansicht „Pads“ oder Soundboard-Leiste im Pult).
- Tastenkürzel je Pad, systemweit – registriert über die globalen Hotkeys der Macro-Buttons-App, die Hotkey-Übersicht zeigt Konflikte.
- MIDI-Mapping (eingebaut), mit LED-Rückmeldung, solange das Pad spielt.
- Macro-Buttons, Web-Fernsteuerung, Stream Deck und Skripte über die Remote-API:

```
Soundboard.Page(0).Pad(3).Play = 1;     Soundboard.Page(0).Pad(3).Stop = 1;
Soundboard.Pad(3).Play = 1;             (Pad 3 der aktiven Seite)
Soundboard.Page(0).Pad(3).Gain = -6;    Soundboard.Current_Page = 1;
Soundboard.StopAll = 1;                 Soundboard.Pad(3).Record = 1;
```

Seiten und Pads zählen wie Kanäle ab 0.

## Berechtigungen

- **Audio im Engine-Prozess verarbeiten** – das Wiedergabe-Modul läuft im Audio-Graph.
- **Dateien in Dokumente/Aufnahmen lesen und schreiben** – Sounds laden, Pad-Aufnahmen speichern.

## Braucht

- **Macro-Buttons** für die systemweiten Tastenkürzel (ist vorinstalliert).
