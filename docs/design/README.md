# Design drafts

Drafts for approval before the interface is built (brief 0c). All drafts are on an interactive design canvas at Claude: [SoundBar Designs](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ). The link is private and has to be shared through "Share" before passing it on.

| Draft | Content | Status |
|---|---|---|
| [App Manager](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-Main) | "Apps" page: filters, categories, list with install/update/progress, detail area with per-channel settings, feature switches, changes, permissions; "Built in" view with all 88 built-in switches. Contains the soundboard app (category "Recording & playback") and the language pack. | look approved (2026-12-05) as the basis for all pages |

**Decision (2026-12-06, supersedes the one below): there is ONE console design.** Every track is a row from left to right (picture of what plays on it, name, horizontal level bar with the fader on it, M/S); a click on a track opens its settings on the right. The three designs A/B/C and the design choice on the welcome screen were removed. The text below is kept as history.

The track rows use flat surfaces and a single selection marker. An app input displays artwork and metadata from the matching Windows media session. The cover, title, artist and timeline stay with the track while it is paused, when Windows reports that session. The inspector still opens on the right. On narrow screens the media directly precedes the fader in the same track row.

First-run setup opens in SoundBar after the Windows installer launches it. Pressing the round button releases a drop from the tap and sends ripples from the point of impact. With reduced motion enabled, the button advances straight to language selection. The last step suggests real audio devices from Windows and lets the user confirm or replace them. The App Manager uses a searchable list with a separate detail pane for actions, permissions and changes.

**Decision (2026-12-05, history):** all three console designs are built. The user picks one on the welcome screen at the first start (setting `ui.console_design`, default A) and can switch at any time in the settings. The App Manager look applies to all of them.

| Draft | Content | Status |
|---|---|---|
| [Console A – channel strips](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultA) | Classic console: channel strips side by side (hardware, virtual, app channels), buses A and B on the right. Per channel gate, compressor, pan, EQ/FX, bus routing A1–B3, fader with stereo meter, M/S/mono. Unused channels and buses collapsed. Soundboard bar (app) at the bottom, recorder at the top. | built; selectable on the welcome screen |
| [Console B – matrix](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultB) | Routing first: rows = inputs, columns = buses; every cell toggles the routing and shows the matrix level (right-click = enter a value). Bus sums at the bottom, inspector on the right with device, driver API, matrix level per bus and modules. Scales to many channels. | built; selectable on the welcome screen |
| [Console C – focus](https://claude.ai/artifact/YM792vcg2nikRZDs52T3wQ#artboard-PultC) | Narrow channel strips at the top, the selected channel large below: 6-band EQ with curve, dynamics with gain reduction, de-esser from the voice tools app. Soundboard with pages and "Record pad", recorder and scenes on the right. Meant for streamers. | built; selectable on the welcome screen |

Common to all console drafts:
- Recorder (built in) with record, play, stop and elapsed time; source B3, WAV 24 bit.
- Meters with peak hold: green up to −12 dB, yellow up to −3 dB, red above. In the drafts the levels are simulated at about 12 frames/s; the real console draws at 60 frames/s.
- Faders with a travel of −60 … +12 dB (0 dB at about 80 % of the travel). Double-click = default, right-click = enter a value (console A, matrix cells in B), arrow keys = step.
- Tweaks: theme dark/light/high contrast, accent color, scaling 75–200 %.
- Interface language: English; with the language pack, right-to-left languages (Arabic, Urdu, Persian) mirror the layout.

Design rules (from the brief): dense lists instead of tile walls, warm grays, one freely chosen accent color, signal colors only with meaning (level, mute, solo, record), IBM Plex Sans + IBM Plex Mono with tabular figures, 4 px grid, radii 2–3 px, 1 px lines instead of shadows, own line icons, no emojis, motion only 120 ms when expanding/collapsing and for meters.

Versions, sizes, device names, levels and status values in the drafts are sample data.
