# Voicemeeter Import

Import supported settings from a Voicemeeter XML file and review unmapped values.

Settings → General → Voicemeeter Import: choose the XML file. Every strip or bus element becomes assignments such as `Strip(0).Gain = -3`, which SoundBar maps onto its own parameters; the result shows how many were taken over and lists the rest. Best effort: the exact file format was not available when this was written.
