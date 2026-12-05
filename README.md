# KlangWerk 2

Virtueller Audio-Mixer für Windows 10/11 mit eigenen virtuellen Treibern – Funktionsumfang wie Voicemeeter Potato + VB-Cable A–D + Hi-Fi Cable, aber jede Anzahl, jeder Bereich und jede Funktion frei einstellbar und abschaltbar. Zusatzfunktionen kommen als **Apps** von GitHub und werden im **App-Manager** per Knopf installiert, aktualisiert und eingestellt. Kompletter Neubau, kein Code der alten Version.

## Stand: Phase 1

| Teil | Datei | Status |
|---|---|---|
| Architektur und Tech-Stack | [docs/architektur.md](docs/architektur.md) | Entwurf zur Freigabe |
| App-Manager (Pakete, Katalog, Ablauf, Sicherheit) | [docs/apps.md](docs/apps.md) | Entwurf zur Freigabe |
| Abweichungen und Annahmen | [docs/abweichungen.md](docs/abweichungen.md) | aktuell |
| Parameter-Datenmodell (478 Parameter) | [model/parameters.toml](model/parameters.toml) → [docs/parameter-referenz.md](docs/parameter-referenz.md) | fertig |
| Funktionskatalog (126 Schalter, 88 eingebaut) | [model/features.toml](model/features.toml) → [docs/funktionen.md](docs/funktionen.md) | fertig |
| App-Katalog (21 Apps, 4 vorinstalliert) | [model/apps.toml](model/apps.toml) → [docs/apps-katalog.md](docs/apps-katalog.md) | Vorschlag |
| Generator mit Prüfregeln + Tests | [model/generate.py](model/generate.py), [model/test_generate.py](model/test_generate.py) | fertig, 17 Tests |
| App-Paket- und Katalog-Werkzeuge + Tests | [tools/release/](tools/release/) | fertig, 13 Tests |
| Erste App: Soundboard (Paketquelle, Beschreibung, Symbol) | [apps/kw.soundboard/](apps/kw.soundboard/) | Gerüst – Code in Phase 6 |
| CI und App-Release-Workflow | [.github/workflows/](.github/workflows/) | Gerüst |
| Entwurf App-Manager-Seite | [docs/design/](docs/design/) | Optik freigegeben |
| Kern-Bibliothek C++ (Datenmodell, SemVer, SHA-256, minisign, Update-Logik) | `core/`, `tests/` | offen |
| Entwürfe des Hauptpults: A Kanalzüge, B Matrix, C Fokus | [docs/design/](docs/design/) | zur Auswahl – UI wird erst danach gebaut |

## Prüfen

```bash
python3 model/generate.py --check
```

```bash
python3 -m unittest discover -s model -p "test_*.py"
```

```bash
python3 -m unittest discover -s tools/release -p "test_*.py"
```

Nach Änderungen an `model/*.toml` den Generator ohne `--check` ausführen; er schreibt die Referenzen in `docs/` neu.

## App veröffentlichen

```bash
git tag app-kw.voice-tools-v1.0.0
```

```bash
git push origin app-kw.voice-tools-v1.0.0
```

Der Workflow `apps.yml` baut das Paket, legt das Release an und erneuert den signierten Katalog (Secret `MINISIGN_SECRET_KEY` nötig).

## Hinweis zur Entwicklungsumgebung

Auf dem Entwicklungsrechner (Linux) gibt es keinen C/C++-Compiler. Python-Teile laufen lokal; der C++-Kern wird über die CI oder eine lokal installierte Toolchain gebaut.
