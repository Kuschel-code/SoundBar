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
| Release-Werkzeuge: App-Paket, Katalog, KlangWerk-Release mit Delta, minisign | [tools/release/](tools/release/) | fertig, 27 Tests |
| Kern C++: Datenmodell, Funktionsschalter, SemVer, SHA-256, minisign, Update-Plan, Rollback | [core/](core/), [tests/](tests/) | geschrieben; Bau und Tests in der CI (Linux + Windows) |
| AppHost (Audio-Module laden, Dienste starten und überwachen) und Katalog-Client | [core/include/kw/apphost.hpp](core/include/kw/apphost.hpp), [catalog_client.hpp](core/include/kw/catalog_client.hpp) | ebenso; in Phase 2 wird er Teil der Engine |
| Modul-Schnittstelle für Apps (C-ABI) | [sdk/include/klangwerk/kw_module.h](sdk/include/klangwerk/kw_module.h) | ABI 1 |
| Entwickler-Werkzeug `kwtool` | [tools/kwtool/](tools/kwtool/) | fertig |
| CI, Release- und App-Workflow | [.github/workflows/](.github/workflows/) | fertig; Signaturschlüssel als Secret hinterlegt |
| Erste App: Soundboard (Paketquelle, Beschreibung, Symbol) | [apps/kw.soundboard/](apps/kw.soundboard/) | Gerüst – Code in Phase 6 |
| Entwurf App-Manager-Seite | [docs/design/](docs/design/) | Optik freigegeben |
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

C++-Kern (braucht CMake ≥ 3.24, einen C++20-Compiler und Python ≥ 3.11):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel && ctest --test-dir build --output-on-failure
```

Nach Änderungen an `model/*.toml` den Generator ohne `--check` ausführen; er schreibt die Referenzen in `docs/` neu. Nach Änderungen an den Testdaten `python3 tests/data/make_vectors.py`.

## Veröffentlichen

KlangWerk selbst (Version muss zu `version.json` passen):

```bash
git tag v2.0.0-alpha.1
```

```bash
git push origin v2.0.0-alpha.1
```

`release.yml` baut unter Windows, schnürt Vollpaket und Delta, signiert Manifest und Prüfsummen mit minisign und legt das Release an. Ohne Tag (manuell gestartet) ist es ein Probelauf.

Eine App:

```bash
git tag app-kw.soundboard-v1.0.0
```

```bash
git push origin app-kw.soundboard-v1.0.0
```

`apps.yml` baut das Paket, legt das Release an und erneuert den signierten Katalog.

## Hinweise zur Entwicklungsumgebung

- Auf dem Entwicklungsrechner (Linux) gibt es keinen C/C++-Compiler; den C++-Kern baut und testet die CI.
- Der Projektordner liegt auf einem Netzlaufwerk, das die Dateirechte nicht unterstützt, die git braucht. Die Git-Daten liegen deshalb lokal unter `~/.local/share/klangwerk/KlangWerk.git`; die Datei `.git` im Projektordner verweist darauf. Auf anderen Rechnern einfach von GitHub klonen.
- Der geheime Release-Schlüssel liegt nur als GitHub-Secret und unter `~/.config/klangwerk/` – offline sichern. Der öffentliche Teil ist `keys/klangwerk-release.pub`.
