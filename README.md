# LARSEN

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="LARSEN boot screen: a wave running the whole way round a ring, growing from green to amber, clipping red, and closing back into its own beginning; three faders inside">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: the desk. Three channels, each the pitch it howls at, its level and its gain against the edge; the routing as rings and arrows; the three faders and TAME / WILD">
</p>
<p align="center">
  <img src="docs/screenshots/edit.png" width="320" alt="EDIT page: a channel's loop gain across the frequencies, a peak at its band, the edge a dotted line; the pitch asked for and the pitch it howls at">
  <img src="docs/screenshots/seq.png" width="320" alt="SEQ page: five steps of notes, and under them two recorded motion lanes, a fader and TAME / WILD">
</p>

> [!WARNING]
> Not yet tested on a real FM-1: use at your own risk.

LARSEN is a **no-input mixing desk** on the **M‑VAVE FM‑1**. Nothing goes in: three channels feed back into
themselves, and every sound is the desk **howling** (the *Larsen effect*). There is no oscillator anywhere.

- **Three channels, each a loop**: a sharp EQ band (the pitch), a fader (the loop gain), a saturator, and back into an
  input. Over **THE EDGE** (fader 50, a loop gain of 1) a channel howls; under it, it rings out and falls silent.
- **The keys play it**: a key moves a channel's band to its note (in the scale) and opens its fader. A short ping at
  the note on every key decides which pitch wins. The bands are tuned for the loop's own delay: in the sound check,
  the howl sits **within 4 cents** of the note from C2 to B6. The screen reads the real pitch back off the sound.
- **TAME / WILD** on one knob: a rider inside each loop holds the howl clean and steady, or a hard, lopsided saturator
  lets it clip, growl and jump.
- **Six routings** (ALGORITHM): SOLO, PAIR, CHAIN, CROSS, RING (one loop through all three bands: it howls where they
  agree), ALL. **LOOP** puts 1 to 16 whole waves of the note in a loop: still in tune, slower, with a growl.
- **A limiter you cannot turn off**: DC blocker, peak limiter, soft ceiling at about −6 dB, whatever the loops do.
- **The SEQ records your knobs**: with PLAY running and REC on, every knob you turn goes into one of **4 motion lanes**,
  played back on every pass (half speed, double, backwards). And 32 steps of notes, an ARP with **LATCH** (both
  hands free for the knobs), the keys **transposing the SEQ and / or the ARP** on GLO, an LFO (pitch, feedback,
  sharpness, loop, colour, return), a tempo **echo** whose **RETURN** feeds the desk again, 48 scales.
- **8 sounds and 8 USER slots**. Every button does what it says; one page each.
- **Dinghy inside**: MIDI clock sync, MIDI in and out, USB audio, FM‑1 Mirror, the backup page.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.2** builds as `larsen_0.0.2.fwsc` (on the `build` branch; a tagged release: `larsen-0.0.2.fwsc`). The
host tests and the sound check pass.

## Build

LARSEN builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow,
the JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS:
through Docker). `sh tests/run_host.sh` runs LARSEN on your computer: the screens as PNG, the sound as WAV;
`python3 tests/sound_check.py` checks the tuning, the edge, every sound and the worst cases. Every push to `main`
builds the package on GitHub and leaves it on the `build` branch.

## Credits

LARSEN is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI clock sync, MIDI,
mirror and backup kit), which carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work, as [SINEFX](https://github.com/jaak-stjaaques/SineFx) has
it. The scales and the look of the pages come from SINEFX, [SWELL](https://github.com/jaak-stjaaques/Swell),
[LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and [BUOY](https://github.com/jaak-stjaaques/BUOY). The
screen font is [IBM Plex Mono](https://github.com/IBM/plex). The idea is the no-input mixing board, as Toshimaru
Nakamura plays it, and before him every microphone too close to its speaker.

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed assets.
