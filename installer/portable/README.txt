SoundBar portable edition

macOS 12 or later (Apple Silicon and Intel)
  Extract the ZIP and open SoundBar.app. SoundBar uses Core Audio for inputs and
  outputs. Allow microphone access in System Settings if prompted.
  This alpha app uses an ad-hoc signature. It is not notarized by Apple.
  If macOS blocks the downloaded app, see Apple's guidance for unnotarized
  apps: https://support.apple.com/en-us/102445

Linux x86-64 (glibc 2.35 or later)
  Extract the archive and run ./SoundBar from the extracted folder.
  It uses the system ALSA library (libasound.so.2). The default device follows
  the machine's ALSA configuration, including a PipeWire or PulseAudio bridge
  when installed. The native window uses GJS and the GTK 3 and WebKitGTK 4.1
  introspection libraries. With those missing, the launcher opens the local
  mixer in the default browser using xdg-open.

Close the native window or use Ctrl+C in the terminal to stop the audio engine.
Pass --browser to open the mixer in the browser instead. The first
run offers the bundled language pack and lets you choose audio devices.
Recordings default to Documents/SoundBar/Recordings.

The mixer, EQ and cassette playback run locally. Per-application capture,
ASIO, VB-CABLE integration, global hotkeys and automatic updates are part of
the Windows edition. The portable editions include the offline language pack.
