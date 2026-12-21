# Changelog

## 0.0.3

- The boot screen without the line under the name: only the logo, LARSEN and the version.

## 0.0.2

LARSEN's first release, tested on a real FM-1: a no-input mixing desk on the FM-1. Three channels feed back into
themselves, with no oscillator anywhere; over THE EDGE a channel howls at its EQ band's pitch, and the keys move the bands
in tune. TAME / WILD, six routings, an echo whose RETURN feeds the desk, a limiter that always holds, and a SEQ that
records your knob moves. Everything in 0.0.1 below, and:

- **ARP LATCH**: ARP pressed again goes OFF > ON > LATCH. In LATCH the notes keep playing when you let go of the keys,
  so both hands are free for the knobs; the next key after letting go starts a new set (keys held together add to it).
- **TRANSPOSE on GLO**: on the GLO page the keys move the SEQ and / or the ARP up and down the scale (the C in the
  middle of the keyboard: no transposition) instead of playing. GLO 2: TRANSPOSE (SEQ+ARP, SEQ or ARP) and STEPS.
- Fixed: the scales with long names (as UKRAINIAN DORIAN) left the SCALE row on GLO empty. They now take the row.

## 0.0.1

The first LARSEN, on Dinghy (taken from SINEFX 0.0.1's platform).

- **A no-input mixing desk**: three channels, each a loop (an EQ band, a fader, a saturator), feeding back into
  themselves. No oscillator. Over **THE EDGE** (fader 50, a loop gain of 1) a channel howls at its band's pitch.
- **The keys play it**: KEYS POLY (a channel a key), ALL (the three together, SPREAD in unison, octaves, fifths, major,
  minor, cluster), SELECTED. A key opens a fader (ENV: ATTACK, RELEASE, FLOOR from SILENT to DRONE) and pings the
  note into the loop (STRIKE). **HOLD** (hold SEL) keeps the channels open.
- **In tune**: the bands lean against the loop's own delay and its DC blocker. `tests/sound_check.py`: the howl within
  4 cents of the note from C2 to B6; the screen reads each channel's pitch back off the sound.
- **TAME / WILD** (a rider in each loop, or a hard lopsided saturator), **SHARPNESS**, **LOOP** (TIGHT, or 1 to 16
  whole waves of the note), **COLOR** (the sound outside the band, round the loop too).
- **Six routings** on ALGORITHM: SOLO, PAIR, CHAIN, CROSS, RING, ALL. **KICK** (tap SEL): noise into every input.
- **ECHO** with **RETURN** into the desk; an LFO on PITCH, FEEDBACK, SHARPNESS, LOOP, COLOR or RETURN, the three
  channels a third of a cycle apart.
- **The limiter**: DC blocker, peak limiter, soft ceiling at about −6 dB. The sound check drives every routing with the
  faders, WILD and the RETURN full: the peak stays under the ceiling.
- **MOTION**: with PLAY running and REC on, every knob turned is recorded into one of 4 lanes (64 points over the
  loop), played back at HALF, AS RECORDED, DOUBLE or BACKWARDS speed. Hold REC: clear. A 32-step SEQ of notes, an ARP,
  48 scales, MIDI in and out (CC 20–22 the faders, CC 74 TAME / WILD), clock sync, FM-1 Mirror, the backup page.
- 8 factory sounds (FIRST HOWL, GLASS ORGAN, THE EDGE, BAD CABLE, RING OF THREE, SUBMARINE, WASP NEST, TIDE POOL),
  8 USER slots.
- The loops run at the full 44.1 kHz, 32-bit integer maths where it fits.
- The boot logo: a wave growing the whole way round a ring, clipping, and closing back into its own beginning; three
  faders inside.
