# Design-Entwürfe

Entwürfe zur Freigabe, bevor die Oberfläche gebaut wird (Auftrag 0c). Alle Entwürfe liegen auf einer bedienbaren Design-Fläche bei Claude: [KlangWerk Entwürfe](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ). Der Link ist privat und muss zum Weitergeben über „Teilen“ freigegeben werden.

| Entwurf | Inhalt | Stand |
|---|---|---|
| [App-Manager](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-Main) | Seite „Apps“: Filter, Kategorien, Liste mit Installieren/Aktualisieren/Fortschritt, Detailbereich mit Einstellungen pro Kanal, Funktionsschaltern, Änderungen, Berechtigungen; Ansicht „Eingebaut“ mit allen 88 eingebauten Schaltern. Enthält die Soundboard-App (Kategorie „Aufnahme & Wiedergabe“). | Optik freigegeben (05.12.2026) als Grundlage für alle Seiten |
| [Pult A – Kanalzüge](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultA) | Klassisches Pult: Kanalzüge nebeneinander (Hardware, virtuell, App-Kanäle), rechts die Busse A und B. Je Kanal Gate, Kompressor, Panorama, EQ/FX, Bus-Zuweisung A1–B3, Fader mit Stereo-Pegel, M/S/Mono. Ungenutzte Kanäle und Busse eingeklappt. Unten die Soundboard-Leiste (App), oben der Recorder. | zur Auswahl |
| [Pult B – Matrix](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultB) | Routing zuerst: Zeilen = Eingänge, Spalten = Busse; jedes Feld schaltet die Zuweisung und zeigt den Matrix-Pegel (Rechtsklick = Wert eingeben). Bus-Summen unten, Inspektor rechts mit Gerät, Treiber-API, Matrix-Pegel je Bus und Modulen. Skaliert auf viele Kanäle. | zur Auswahl |
| [Pult C – Fokus](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultC) | Schmale Kanalzüge oben, darunter der gewählte Kanal groß: 6-Band-EQ mit Kurve, Dynamik mit Gain-Reduktion, De-Esser aus der App Stimm-Werkzeuge. Rechts Soundboard mit Seiten und „Pad aufnehmen“, Recorder und Szenen. Für Streamer gedacht. | zur Auswahl |

Gemeinsam in allen Pult-Entwürfen:
- Recorder (eingebaut) mit Aufnahme, Wiedergabe, Stopp und Laufzeit; Quelle B3, WAV 24 bit.
- Pegelanzeigen mit Peak-Hold: grün bis −12 dB, gelb bis −3 dB, rot darüber. Im Entwurf sind die Pegel simuliert und laufen mit etwa 12 Bildern/s; das echte Pult zeichnet mit 60 Bildern/s.
- Fader mit Regelweg −60 … +12 dB (0 dB bei etwa 80 % des Wegs). Doppelklick = Standard, Rechtsklick = Wert eingeben (Pult A, Matrix-Felder in B), Pfeiltasten = Schritt.
- Tweaks: Theme dunkel/hell/hoher Kontrast, Akzentfarbe, Skalierung 75–200 %.

Gestaltungsregeln (aus dem Auftrag): dichte Liste statt Kachelwand, warme Grautöne, eine frei wählbare Akzentfarbe, Signalfarben nur mit Bedeutung (Pegel, Mute, Solo, Aufnahme), IBM Plex Sans + IBM Plex Mono mit Tabellenziffern, 4-px-Raster, Radien 2–3 px, 1-px-Linien statt Schatten, eigene Linien-Symbole, keine Emojis, Bewegung nur 120 ms beim Ein-/Ausklappen und bei Pegeln.

Versionen, Größen, Gerätenamen, Pegel und Status-Werte in den Entwürfen sind Beispieldaten.
