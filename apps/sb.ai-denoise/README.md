# Noise Filter

In the details for an input channel, turn on Noise Filter and set the
strength. **Steady noise** targets fans, hiss and room tone.
**Speech with changing noise** follows broadband changes faster and
preserves narrow peaks that can carry voiced speech.

The filter uses spectral analysis and adds 512 samples of delay while active,
about 11 ms at 48 kHz. These modes use signal processing. Neural noise reduction
is a separate planned feature.
