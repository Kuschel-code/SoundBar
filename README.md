# SoundBar

Virtual audio mixer for Windows 10/11 with its own virtual drivers – the feature set of Voicemeeter Potato + VB-Cable A–D + Hi-Fi Cable, but every count, every range and every feature can be set freely and switched off. Extra features come as **apps** from GitHub and are installed, updated and configured with one button in the **App Manager**. The interface is in English; the **language pack** app adds 30 more languages. A complete rewrite with no code from the old version.

## Status: phase 1

| Part | File | Status |
|---|---|---|
| Architecture and tech stack | [docs/architecture.md](docs/architecture.md) | draft for approval |
| App Manager (packages, catalog, flow, security) | [docs/apps.md](docs/apps.md) | draft for approval |
| Translations and the language pack | [docs/i18n.md](docs/i18n.md) → [docs/translations.md](docs/translations.md) | done, 31 languages |
| Deviations and assumptions | [docs/deviations.md](docs/deviations.md) | current |
| Parameter data model (478 parameters) | [model/parameters.toml](model/parameters.toml) → [docs/parameters.md](docs/parameters.md) | done |
| Feature catalog (127 switches, 88 built in) | [model/features.toml](model/features.toml) → [docs/features.md](docs/features.md) | done |
| App catalog (22 apps, 4 preinstalled) | [model/apps.toml](model/apps.toml) → [docs/app-catalog.md](docs/app-catalog.md) | proposal |
| Generator with validation rules + tests | [model/generate.py](model/generate.py), [model/test_generate.py](model/test_generate.py) | done, 27 tests |
| Release tools: app package, catalog, SoundBar release with delta, minisign | [tools/release/](tools/release/) | done, 27 tests |
| C++ core: data model, feature switches, SemVer, SHA-256, minisign, update plan, rollback, translations | [core/](core/), [tests/](tests/) | written; built and tested in CI (Linux + Windows) |
| AppHost (loads audio modules, starts and supervises services) and catalog client | [core/include/sb/apphost.hpp](core/include/sb/apphost.hpp), [catalog_client.hpp](core/include/sb/catalog_client.hpp) | same; becomes part of the engine in phase 2 |
| Module interface for apps (C ABI) | [sdk/include/soundbar/sb_module.h](sdk/include/soundbar/sb_module.h) | ABI 1 |
| Developer tool `sbtool` | [tools/sbtool/](tools/sbtool/) | done |
| CI, release and app workflows | [.github/workflows/](.github/workflows/) | done; signing key stored as a secret |
| Apps: soundboard (scaffold, code in phase 6) and language pack | [apps/sb.soundboard/](apps/sb.soundboard/), [apps/sb.language-pack/](apps/sb.language-pack/) | language pack ready to publish |
| App Manager page design | [docs/design/](docs/design/) | look approved |
| Main console designs: A channel strips, B matrix, C focus | [docs/design/](docs/design/) | all three are built; chosen in the installer |

## Checks

```bash
python3 model/generate.py --check
```

```bash
python3 -m unittest discover -s model -p "test_*.py"
```

```bash
python3 -m unittest discover -s tools/release -p "test_*.py"
```

C++ core (needs CMake ≥ 3.24, a C++20 compiler and Python ≥ 3.11):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel && ctest --test-dir build --output-on-failure
```

After changing `model/*.toml`, `i18n/ui.toml` or a translation, run the generator without `--check`; it rewrites the references in `docs/` and `i18n/en.json`. After changing the test data, run `python3 tests/data/make_vectors.py`.

## Publishing

SoundBar itself (the version must match `version.json`):

```bash
git tag v1.0.0-alpha.1
```

```bash
git push origin v1.0.0-alpha.1
```

`release.yml` builds on Windows, creates the full package and the delta, signs the manifest and the checksums with minisign and creates the release. Without a tag (started manually) it is a dry run.

An app, for example the language pack:

```bash
git tag app-sb.language-pack-v1.0.0
```

```bash
git push origin app-sb.language-pack-v1.0.0
```

`apps.yml` builds the package, creates the release and renews the signed catalog.

## Development environment notes

- The development machine (Linux) has no C/C++ compiler; CI builds and tests the C++ core.
- The project folder is on a network drive that does not support the file permissions git needs. The git data therefore lives locally in `~/.local/share/soundbar/SoundBar.git`; the `.git` file in the project folder points to it. On other machines simply clone from GitHub.
- The secret release key exists only as a GitHub secret and in `~/.config/klangwerk/minisign-release.key` (created before the rename; `tools/release/new_signing_key.py` now uses `~/.config/soundbar/`) – back it up offline. The public part is `keys/soundbar-release.pub`.
