# Etchez

![Etchez](docs/screenshots/etchez.png)

A red drawing toy that plays what you draw, by **GreasyCratez**, for standalone Akai MPCs. Two white knobs move a fine
pen line over a grey screen. A sweep locked to the MPC's tempo runs along the drawing and turns it into bells, chords,
bass and clicks in the key you choose. Play it as a game, or leave it running as an endless ambient tune.

Needs MPC OS **3.10.1 or later** with **Preferences → Enhancements (Beta) → Enable Enhancements** and **External Plugin
Support** switched on. It is an instrument (Plugin Track) and does not run on the MPC Sample.

## The game

Tap **GAME**. Dots appear on the screen; run your line through them before the bars are up. Every dot you catch blooms
into a flower and stays in the tune as a bell. Catch them on the beat and in a row, and the combo climbs from x1 to x8,
bringing the band in one part at a time: clicks, pad, bass, sparkle. When the bars run out you get your score, and
**KEEP PLAYING** carries on with the tune you just drew. The five best scores are saved with the MPC project.

No game needed: turn the knobs on any program and it plays. **SHAKE!** wipes the screen.

**STOP** silences everything at once, echo and reverb too, whatever is going on. It stays silent, even while you draw,
until you tap **PLAY** or **GAME** or start the MPC. A game is held where it was: PLAY goes on with it, GAME starts a new one.
**PLAY** also pauses the tune, but lets it ring out, and drawing brings it back. The MPC's own PLAY and STOP work too.

## How a line becomes music

| You draw | You hear |
|---|---|
| a flat line | a pulse on the groove; the longer the line, the longer it hums |
| an upright line | a strum through the chord, in the direction you drew it |
| a slope | a run of melody |
| a corner | a woody click |
| a flower (a caught dot) | a bell |

Higher on the screen is higher in pitch, over three octaves of the chosen scale. The four quarters of the screen carry
four chords. The more you draw, the fuller the pad, bass and drums. The pen itself also sounds at once, snapped to the
next beat division. Pads and keys play the lead voice in the chosen key, and the chords follow them while held.

## Pages and Q-Links (columns, top to bottom)

- **PLAY**: Draw X, Draw Y, Echo, Rhythm. You can also draw with a finger.
- **TUNE**: Key, Scale, Chords, Voice · Groove, Snap, Swing, Sweep · Lead, Pad, Bass, Rhythm · Echo, Space, Lines Last,
  Volume. The twelve keys along the bottom pick the key with one tap and play its chord.
- **SCORES**: the five best, Game Length (16 to 48 bars), Clear Scores, how to play.

12 keys, 8 scales, 8 chord journeys, 8 voices (Music Box, Kalimba, Felt, Glass, Harp, Vibes, Celesta, Bowed), 8 grooves,
30 programs. **Lines Last** makes old lines fade after 4 to 32 bars, so the tune keeps changing.

## Status: 0.2.2

- **0.2.2** adds 18 programs. Tested on an MPC Key 61 (MPC OS 3.11).
- **0.2.1, the first public release. Tested on an MPC Key 61 (MPC OS 3.11).** Not tested on other MPC models.
- Also checked on a Windows PC: engine and plugin tests, the SDK's validator and host simulator, 32- and 64-bit ARM
  builds, and a robot that plays a whole game with the mouse through the real screen (`tests/play_editor.py`).
- The preset-report tool flags one line on purpose: moving the Draw Y knob draws on the screen, so the MPC is told about
  the new line. A turned knob itself is never sent back (`tests/dsp_test.cpp`).
- CPU: about 2 to 2.6 % of one core of a desktop PC at its fullest. On an MPC: not measured.
- No MPE, no MIDI out. After loading it stays silent until you touch it or press PLAY.

## Install

Copy the folder `GreasyCratez - VST - Etchez` into a `VST2 Plugins` folder on one of the MPC's drives, restart the MPC and
load Etchez on a Plugin Track.

## Building

```bash
python tools/build_all.py          # tests, skin, tile, arm32 + arm64, checks, zip
python tools/build_all.py test     # tests only
python tests/play_editor.py        # Windows: the robot player (needs `python tools/desktop_all.py Etchez` first)
```

The plastic and the knobs are Blender renders kept in `tools/chassis/`:
`python tools/desk_wood.py && python tools/toy_paint.py`, then `blender -b -P tools/render_toy.py -- --plates --knobs`.

## Changes

- **0.2.2** (2026-12-30): 18 new programs with new drawings, 30 in all.
- **0.2.1** (2026-12-22): a STOP key, and the MPC's STOP now stops a running game as well. First public release.
- **0.2.0** (2026-12-22): a rewrite of 0.1.0, whose screen used property names the MPC does not know. Drawings from
  0.1.0 do not carry over.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT, Copyright (c) 2026 GreasyCratez. Fonts used in the pictures, all SIL Open Font License (texts in `tools/fonts/`): Sedgwick Ave Display, Barlow Semi
Condensed, Archivo Black.
