# SoundBar

<!-- installer-download -->
[![Windows installer](https://img.shields.io/badge/Windows-x64-2876c8)](https://github.com/Kuschel-code/SoundBar/releases/download/v1.0.0-alpha.18/SoundBar-Setup-1.0.0-alpha.18.exe)
[![macOS universal app](https://img.shields.io/badge/macOS-Apple_Silicon_%2B_Intel-2876c8)](https://github.com/Kuschel-code/SoundBar/releases/download/v1.0.0-alpha.18/SoundBar-1.0.0-alpha.18-macos-universal.zip)
[![Linux archive](https://img.shields.io/badge/Linux-x64-2876c8)](https://github.com/Kuschel-code/SoundBar/releases/download/v1.0.0-alpha.18/SoundBar-1.0.0-alpha.18-linux-x64.tar.gz)
<!-- /installer-download -->
![Claude Opus 5.5](https://img.shields.io/badge/Claude-Opus_5.5-b46744)
![ChatGPT Astra and OpenAI Codex](https://img.shields.io/badge/ChatGPT-Astra_%2F_Codex-257e70)

SoundBar is an audio mixer for Windows, macOS and Linux. Route audio inputs, shape sound per track and record mixes with the built-in cassette.

## Get started

- **Windows 10 2004+ and Windows 11 (x64)** — Run the installer and open SoundBar. The desktop interface uses WebView2. Windows 11 is the target for capturing individual apps.
- **macOS 12+ (Apple Silicon and Intel)** — Extract the ZIP and open `SoundBar.app`. The mixer opens in its own window and uses Core Audio. This alpha build is ad-hoc signed.
- **Linux (x64, glibc 2.35+)** — Extract the archive and run `./SoundBar` from the extracted folder. The mixer uses ALSA and opens in a native window with GJS, GTK 3 and WebKitGTK 4.1. On systems without those window libraries, it opens in the default browser via `xdg-open`.

Choose a language and confirm your audio devices on first start. Open **Reference** in SoundBar to search settings, features and add-ons. The new macOS and Linux editions cover hardware audio, mixing, EQ and cassette playback, and include the offline language pack. App capture, automatic updates and the downloadable App Manager catalog are available in the Windows edition. Python 3.11 or newer is a development dependency.

[Releases](https://github.com/Kuschel-code/SoundBar/releases) · [Settings reference](docs/parameters.md) · [Add-on catalog](docs/app-catalog.md) · [Development](docs/development.md)
