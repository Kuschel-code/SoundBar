# SoundBar development

Use CMake 3.24 or newer, a C++20 compiler and Python 3.11 or newer. The [Windows checklist](windows-session-prompt.md) covers the native app, hardware and installer. In the Start menu, **SoundBar Self-test** writes a report to the desktop.

```bash
python3 model/generate.py --check
python3 -m unittest discover -s model -p 'test_*.py'
python3 -m unittest discover -s tools/release -p 'test_*.py'
node --test ui/tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Run `python3 model/generate.py` after editing the model, translations or `version.json`. It updates the generated reference and the README installer link. For a local browser preview, run `node tools/ui-dev/mock-engine.mjs` and open `http://127.0.0.1:41899/?token=dev`.

[Architecture](architecture.md) · [App packaging](apps.md) · [Translations](i18n.md) · [Optional driver](driver.md)

ASIO is a trademark and software of Steinberg Media Technologies GmbH. SoundBar uses the ASIO SDK under Steinberg's licence.
