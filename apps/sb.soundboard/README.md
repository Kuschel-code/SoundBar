# Soundboard

Use the Soundboard tab to play audio clips through the last virtual input.
Route that input to the buses where the pads should be heard. Each pad has
its own level, fades, playback mode and choke group.

In Settings, select a pad. **Import audio** accepts files decoded by the host
WebView, including MP3 and FLAC on supported systems. You can also drop a file
on a pad. SoundBar converts imported clips, up to three minutes each, to WAV
files in the app's local library. The source file stays where it was.
Existing WAV paths still work.

**Preview pad** plays the selected clip through the system's default audio
output without routing it through the SoundBar mixer. On Windows, set a pad's
global keyboard shortcut using a function key or modifiers such as
`Ctrl+Alt+F1`. Releasing the key stops a pad in hold mode.

Removing the Soundboard package removes its imported library. Source files and
WAV files selected by path are kept on disk.
