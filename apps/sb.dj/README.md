# DJ Decks

Install **DJ Decks** in the App Manager to open the **DJ** tab next to Equalizer.

Drop one audio file on each deck or use **Load track**. Supported formats are
those decoded by the host WebView, typically MP3, WAV, FLAC, AAC or Ogg.
The decoder runs locally. Each track can be up to 12 minutes long.

Each deck has a waveform, play/pause, cue and tempo controls, a level fader
and a BPM estimate. Adjust BPM by hand when the estimate is missing or picks
half or double the beat. **Match tempo** matches the other deck's effective
tempo. Start and position the tracks manually to align their beats. The tempo
control changes pitch along with speed.

Use the crossfader to mix the decks and select an output bus. The mix passes
through the **DJ** track in the console, where you can see the playing titles
and use the usual mixer controls. Switching tabs keeps the audio playing.
Colors follow the SoundBar palette; deck A is teal, deck B amber.
Disabling or removing the app stops both decks and hides the tab and track.

The deck buffers are held in memory. Load the songs again after quitting SoundBar.
