# Soundboard

Pads that play sounds through their own channel on the console. Where the sound goes is decided by that channel's normal routing – by default A1 (headphones or speakers) and B1 (stream, Discord, OBS).

## How it works

- **Own channel:** On installation the app creates a channel "Soundboard" of type player. It has everything every channel has – fader, mute, EQ, compressor, limiter, bus assignment, FX sends – and can be moved, renamed and put into groups. With the Ducking app it can lower music or be lowered itself.
- **Pads:** 16 pads (4 × 4) on one page; up to 64 pads per page and 16 pages (expert mode: 64 pages). Every page has a name, e.g. "Memes" or "Music".
- **Per pad:** file, label, color, level, fade in, fade out on stop, start and end point, play mode, choke group, target, hotkey.
- **Play modes:** once, restart · once, overlap · start/stop · while held · loop.
- **Choke groups:** pads in the same group stop each other, e.g. so that only one music track plays at a time.
- **Simultaneous sounds:** 8 by default. When all are in use, the oldest one fades out (or the new one is ignored).
- **Level matching:** on load the app measures the loudness of every file (EBU R128) and matches it to −20 LUFS – optionally by peak level, or off. The file itself is not changed.
- **Cue:** a pad can be heard on the cue bus only (default A1); the stream and the call do not hear it.
- **Record to pad:** records a channel or bus straight onto a pad (default: first input, FLAC, at most 30 s). With "pre-roll" the seconds before the press are included; silence at the start and end is removed.
- **Formats:** WAV, FLAC, MP3, OGG Vorbis. Files up to 60 s are kept in memory, longer ones are streamed from disk. Loading and decoding never run in the audio thread.
- **Library:** imported files are copied to `Documents\SoundBar\Soundboard` (can be turned off), so pads keep working when the original is moved. Pages can be exported and imported as a ZIP with all files.

## Triggering

- Click or touch the pad (the "Pads" view or the soundboard bar on the console).
- A system-wide hotkey per pad – registered through the global hotkeys of the Macro Buttons app; the hotkey overview shows conflicts.
- MIDI mapping (built in), with LED feedback while the pad is playing.
- Macro buttons, web remote, Stream Deck and scripts through the remote API:

```
Soundboard.Page(0).Pad(3).Play = 1;     Soundboard.Page(0).Pad(3).Stop = 1;
Soundboard.Pad(3).Play = 1;             (pad 3 of the active page)
Soundboard.Page(0).Pad(3).Gain = -6;    Soundboard.Current_Page = 1;
Soundboard.StopAll = 1;                 Soundboard.Pad(3).Record = 1;
```

Pages and pads count from 0, like channels.

## Permissions

- **Process audio inside the engine process** – the playback module runs in the audio graph.
- **Read and write files in Documents/Recordings** – load sounds, save pad recordings.

## Needs

- **Macro Buttons** for the system-wide hotkeys (preinstalled).
