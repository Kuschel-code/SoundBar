<p align="center">
  <img src="ui/icon.png" width="128" height="128" alt="SoundBar logo">
</p>

<h1 align="center">SoundBar</h1>

<p align="center">A desktop audio mixer for Windows, macOS and Linux. Route audio, shape each track and record your mix.</p>

<div align="center">

[![SoundBar release](https://img.shields.io/github/v/release/Kuschel-code/SoundBar?include_prereleases&filter=v%2A&label=SoundBar&color=2876c8)](https://github.com/Kuschel-code/SoundBar/releases) [![GitHub release asset downloads](https://img.shields.io/github/downloads/Kuschel-code/SoundBar/total?label=Release%20downloads&color=2876c8)](https://github.com/Kuschel-code/SoundBar/releases) [![MIT license](https://img.shields.io/badge/License-MIT-257e70)](LICENSE) ![Claude Opus 5.5](https://img.shields.io/badge/Claude-Opus_5.5-b46744) ![ChatGPT Astra and OpenAI Codex](https://img.shields.io/badge/ChatGPT-Astra_%2F_Codex-257e70)

<!-- installer-download -->
[![Windows installer](https://img.shields.io/badge/Windows-x64-2876c8)](https://github.com/Kuschel-code/SoundBar/releases) [![macOS universal app](https://img.shields.io/badge/macOS-Apple_Silicon_%2B_Intel-2876c8)](https://github.com/Kuschel-code/SoundBar/releases) [![Linux archive](https://img.shields.io/badge/Linux-x64-2876c8)](https://github.com/Kuschel-code/SoundBar/releases)
<!-- /installer-download -->

</div>

## What you can do

- **Build your mixer.** Use **Add track** to pick a microphone, an output or, on Windows, an app. Drag tracks into order and show each track’s controls in the right-hand panel.
- **Shape the sound.** Adjust gain, mute, solo and routing from the console. Use the per-track and bus equalizer, compressor, gate and other built-in effects. Open **Matrix** to compare routes and change their individual levels.
- **Record with the cassette.** Record a mix with optional pre-roll and separate files for armed inputs. Play the latest take and seek through its waveform in the mixer.
- **Mix two songs.** Install [DJ Decks](apps/sb.dj/README.md) in the App Manager on SoundBar alpha.21 or later. Play local files and route the mix to an output bus.
- **Stay up to date.** SoundBar looks for new releases at every start and while it runs, and installs them by itself (default mode **auto**, Windows). Your settings stay. Change the mode, time window and restart behaviour in **Settings → Updates**.
- **Connect other audio tools.** On Windows, map physical ASIO channels, connect DAWs through SoundBar Virtual ASIO or send separate mixes to apps through installed VB-CABLE devices.

## Get started

| Platform | Requirements | How to start |
| --- | --- | --- |
| **Windows** | Windows 10 version 2004+ or Windows 11 (x64), WebView2 | Run the installer and open SoundBar. Windows 11 is the target for capturing individual apps. |
| **macOS** | macOS 12+ (Apple Silicon and Intel) | Extract the ZIP and open `SoundBar.app`. SoundBar uses Core Audio. The alpha app is ad-hoc signed. |
| **Linux** | x64, glibc 2.35+, ALSA | Extract the archive and run `./SoundBar`. The native window uses GJS, GTK 3 and WebKitGTK 4.1. The default browser opens via `xdg-open` when the window libraries are unavailable. |

On first launch, choose a language and confirm your audio devices. Open **Reference** in the mixer to search settings, features and add-ons. The bundled offline language pack adds 30 languages. The downloadable App Manager catalog and automatic updates are available on Windows.

## Alpha status

The CI builds packages for all three platforms. Hands-on testing with Windows audio interfaces, ASIO hardware and virtual cable setups is still open. See the [Windows test checklist](docs/windows-session-prompt.md) for what to verify.

## Documentation

[SoundBar website](https://kuschel-code.github.io/SoundBar/)

[Settings reference](docs/parameters.md) · [Add-on catalog](docs/app-catalog.md) · [Development and local preview](docs/development.md) · [Pro design boards](docs/design/pro/README.md) · [Releases](https://github.com/Kuschel-code/SoundBar/releases)

Development requires Python 3.11+, CMake and a C++20 compiler.

## License

SoundBar is licensed under the [MIT License](LICENSE). Third-party components are distributed under their respective licenses.
