# LARSEN operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a wave running the whole way round a ring, growing from green to amber, clipping red, and closing back into its own beginning; three faders inside"></p>

LARSEN is a **no-input mixing desk** inside the FM-1. A no-input desk has nothing plugged into it: its outputs are
patched back into its own inputs, and turning a fader up far enough makes it howl, as a microphone does in front of
its speaker (the *Larsen effect*). The EQ decides at what pitch it howls. LARSEN has **no oscillator anywhere**: every
sound you hear is the desk feeding back into itself.

LARSEN has three channels. Each is one loop:

```
         ┌──────────────────────────────────────────────────────────────┐
         ▼                                                              │
 hiss ─► input ─► EQ band (the PITCH) ─► FADER ─► TAME / WILD ─► out ───┘ (ROUTING: to itself, or to the others)
                                                                  │
                                         the three channels ─► ECHO ─► LIMITER ─► the FM-1's output
                                                                  └─► RETURN (the echo back into the inputs)
```

## The edge

Everything in LARSEN turns on one idea: **THE EDGE**.

- A fader **under 50** gives a loop gain under 1. A sound going round the loop gets quieter every time: the channel
  rings for a moment and falls silent.
- A fader **over 50** gives a loop gain over 1. The faint hiss gets louder every time round: the channel **howls**,
  at the pitch of its EQ band.
- **Right at 50**, it takes its time: a howl that grows slowly, wavers, and can die and come back.

The screen shows the edge everywhere: the line in each channel on HOME (the dot is the gain now), the dotted line on
EDIT and ENV. The fader rows turn amber over the edge.

## The first minute

1. Play a key. **FIRST HOWL** is a clean, tame howl: each key moves a channel's EQ band to its note and opens its
   fader over the edge. Let go and it rings out.
2. Play a chord of three keys: each key takes a channel of its own (KEYS: POLY).
3. On **HOME**, turn knob 1 (FADER 1) down under 50 while you hold a key: the howl dies. Bring it back up: it grows
   back from nothing.
4. Turn knob 4 (TAME / WILD) to the right: the howl starts to clip, growl and jump. To the left: it gets cleaner.
5. Tap **SEL**: a **KICK**, a knock on the desk. It shakes a loop into another mode, or wakes up one near the edge.
6. Turn **ALGORITHM**: the **ROUTING**. In RING the three channels make one big loop, and it howls only where they
   agree.
7. **PRESETS** browses the 8 sounds. **SAVE** keeps yours in a USER slot.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | The desk: the three channels, their pitch, level and gain against the edge; the routing. |
| **FX** | The ECHO page: an aux send to a tempo echo, and its RETURN into the desk. |
| **EDIT** | The selected channel's EQ. EDIT again: how the keys play the desk (KEYS, GLIDE, SPREAD, LEVEL). |
| **ENV** | How a key opens a fader: ATTACK, RELEASE, FLOOR, STRIKE. |
| **LFO** | The LFO. LFO again: on / off. |
| **ARP** | The arpeggiator. ARP again: OFF > ON > LATCH (the notes keep playing when you let go). |
| **SEQ** | The sequencer and the motion lanes. Hold SEQ: clear the notes. |
| **GLO** | Key, scale, tempo, octave; here the keys transpose the SEQ and / or the ARP. GLO again: MIDI channel, sync, transpose. |
| **SEL** | **KICK**: a short burst of noise into every input. **Hold SEL: HOLD** (the channels stay open when you let go of the keys; hold SEL again to let them go). While recording notes with the transport stopped: a rest. |
| **OCT− / OCT+** | The octave (−2 .. +2). |
| **PLAY** | Starts and stops the SEQ and the motion lanes (a MIDI clock's transport follows). |
| **REC** | Records notes into the SEQ, and with PLAY running, **knob moves** into the motion lanes. **Hold REC: clear the motion.** |
| **SAVE** | The sound into a USER slot. Also saves the settings. |

| Encoder | |
| --- | --- |
| **SELECT** | The channel EDIT works on (1, 2, 3) |
| **ALGORITHM** | The ROUTING |
| **PRESETS** | The sounds: 8 factory, 8 USER |
| **Knobs 1–4** | The four rows of the page |

## HOME: the desk

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: the desk. Three channels, each the pitch it howls at, its level and its gain against the edge; the routing as rings and arrows; the three faders and TAME / WILD"></p>

Each channel shows:

- its number (underlined: the channel SELECT has chosen);
- **the pitch it howls at**, read from the sound itself, with how many cents off the nearest note it is (a feedback
  loop is never exactly on the note, but LARSEN tunes its bands so that it is close: within a few cents in our tests,
  from C2 to B6). A dash: no clear pitch (silent, or too wild to read);
- **its level**: green, amber near the saturator, red in it;
- **its gain against the edge**: a line from 0.6 to 1.4, the edge the tick in its middle, the gain now a dot (amber
  over the edge).

Under them, **the routing**: a ring under a channel means it hears itself; an arrow, one channel feeding another.

| Knob | |
| --- | --- |
| 1, 2, 3 | **FADER 1, 2, 3**: the loop gain of each channel when a key holds it open. 50 is the edge. |
| 4 | **TAME / WILD**. To the left, TAME: a rider inside each loop holds the howl just under the saturator, so it stays a clean, steady tone however far over the edge the fader is. In the middle (EVEN): the classic desk, a soft saturator; the further over the edge, the more it distorts. To the right, WILD: no rider, and the saturator turns hard and lopsided: the howl clips, growls, and jumps between pitches. |

### ROUTING (ALGORITHM)

| | Where each channel's input comes from |
| --- | --- |
| **SOLO** | Each channel hears only itself: three separate howls. |
| **PAIR** | 1 and 2 hear themselves and half of each other: they pull at each other and beat. 3 alone. |
| **CHAIN** | 1 hears itself; 2 hears itself and half of 1; 3 itself and half of 2. |
| **CROSS** | 1 hears only 2, 2 hears only 1: one loop through both bands. It howls where the two bands overlap. 3 alone. |
| **RING** | 1 > 2 > 3 > 1, and each a little of itself: one loop through all three bands. It howls where they agree (use KEYS: ALL, or wide bands). |
| **ALL** | Each channel hears itself, and a third of each other one. |

## EDIT: a channel's EQ

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT: a channel's loop gain across the frequencies, a peak at its band, the edge a dotted line; the pitch asked for and the pitch it howls at"></p>

The picture is the selected channel's **loop gain across the frequencies**: its EQ band times its fader. The dotted
line is the edge. **Wherever the curve stands over the line, the channel can howl.** At the top: the pitch the band
**asks** for, and the pitch the channel actually **howls** at.

| Knob | |
| --- | --- |
| 1 **PITCH** | The band's note, when no key moves it (the knob walks the scale). The keys move it too. |
| 2 **SHARPNESS** | How narrow the band is (Q 1.5 .. 60). Sharp: a pure, steady tone, slow to start. Wide: quicker, rougher, and it can wander. |
| 3 **LOOP** | **TIGHT**: the howl comes straight back round. **1 to 16 WAVES**: the loop is that many waves of the note long. It stays in tune, but it takes longer to build, gets a growl and lets nearby pitches in. With the LFO on LOOP, it wobbles in and out of tune. |
| 4 **COLOR** | How much of the sound goes round the loop *outside* the band. A little: breath and grit. A lot (with the fader over the edge): the whole desk screams, wherever the loop finds a pitch. |

**EDIT again**: how the keys play the desk.

<p align="center"><img src="screenshots/edit2.png" width="320" alt="EDIT KEYS: how the keys play the desk; KEYS, GLIDE, SPREAD and LEVEL"></p>

| Knob | |
| --- | --- |
| 1 **KEYS** | **POLY**: each key takes a channel of its own (three at a time). **ALL**: every key moves all three channels, spread (below). **SELECTED**: keys play only the selected channel; the other two keep their own pitch. |
| 2 **GLIDE** | How long an open channel takes to slide to a new note. |
| 3 **SPREAD** | With KEYS: ALL, where the three channels go: UNISON (a hair apart: they beat), OCTAVES, FIFTHS, MAJOR, MINOR, CLUSTER. |
| 4 **LEVEL** | The desk's output level, before the limiter. |

## ENV: what a key does

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV: a key opens the fader; ATTACK, RELEASE, FLOOR and STRIKE"></p>

A key **opens a fader**: the loop gain goes from the **FLOOR** up to the fader in the ATTACK time, and back down in
the RELEASE time when you let go. Under the edge the channel then rings out by itself (a high SHARPNESS rings longer).

| Knob | |
| --- | --- |
| 1 **ATTACK** | 5 ms .. 20 s |
| 2 **RELEASE** | 5 ms .. 20 s |
| 3 **FLOOR** | The gain with no key, as a part of the fader. **SILENT** (0): only the keys make it howl. **DRONE** (100): it howls all the time, and the keys only move the pitches. In between: under the edge, the channels rest just quiet; a key pushes them over. |
| 4 **STRIKE** | On every key, a short ping at the note's pitch into the channel. It decides which pitch wins and how quickly the howl starts. 0: the howl grows from the hiss alone, slowly and less sure of its pitch. |

## FX: the ECHO

<p align="center"><img src="screenshots/fx.png" width="320" alt="ECHO: the repeats and the RETURN into the desk; TIME, FEEDBACK, MIX and RETURN"></p>

An aux send from the desk to a tempo echo, and its **RETURN**: the echo fed back into the desk's inputs, a second,
slower loop around the first. With a lot of RETURN and FEEDBACK, the echo keeps the desk going by itself.

| Knob | |
| --- | --- |
| 1 **TIME** | 1/16, 1/8, dotted 1/8, 1/4, dotted 1/4, 1/2 (on the tempo; up to 1.5 s) |
| 2 **FEEDBACK** | How long the repeats go on |
| 3 **MIX** | How much echo you hear |
| 4 **RETURN** | How much echo goes back into the desk (amber over 40%: it starts to run by itself) |

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO ON: the wave on FEEDBACK; TARGET, RATE, DEPTH and SHAPE"></p>

| Knob | |
| --- | --- |
| 1 **TARGET** | PITCH (up to 7 semitones), FEEDBACK (it pushes the faders over the edge and back: a pulse), SHARPNESS, LOOP, COLOR, RETURN |
| 2 **RATE** | 0.02 .. 10 Hz |
| 3 **DEPTH** | Turning it up switches the LFO on |
| 4 **SHAPE** | SINE, TRIANGLE, SQUARE, RANDOM |

The three channels get the LFO a third of a cycle apart (the three dots on the page).

## ARP

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP LATCH: the latched notes going up; PATTERN, RATE, RANGE and GATE"></p>

Hold keys; the ARP plays them into the desk. **PATTERN** (UP, DOWN, UP DOWN, RANDOM, AS PLAYED), **RATE**
(1/4 .. 1/32, triplets), **RANGE** (1 to 3 octaves), **GATE**.

**ARP again** goes **OFF > ON > LATCH**. In **LATCH** the notes keep playing when you let go of the keys: both hands
are free for the knobs. Play new keys (after letting go of all of them) and they replace the old ones; keys held
together add to each other. On the GLO page the keys **transpose** a latched ARP (below).

## SEQ and MOTION

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ: five steps of notes, and under them two recorded motion lanes; RATE, GATE, LENGTH and MOTION"></p>

**Notes.** Press **REC** with the transport stopped and play notes one by one (SEL: a rest). Press REC again to finish.
**PLAY** plays them. With the transport running, REC records over the step that is playing.

**Motion.** With **PLAY running**, press **REC**, then go to any page and turn knobs: **every knob you turn is
recorded**, as it moves, into a **motion lane**, and played back on every pass after that. Up to **4 lanes**: the
SEQ page draws them under the notes, each in its channel's colour (green: a setting of the whole desk). The ROUTING
(ALGORITHM) can be recorded too.

- Turn a recorded knob again with REC on: you record over that lane as the loop goes by.
- Turn a recorded knob **without** REC: you play it by hand; the lane lets go of it until the loop comes round again.
- **Hold REC: clear all the motion.** Hold SEQ (on the SEQ page): clear the notes.
- The loop is the SEQ's length, or **2 bars** when there are no notes.

Feedback makes this more alive than on a usual synth: a loop's sound depends on how it got there, so the same
recorded moves can take it somewhere a little different on every pass.

| Knob | |
| --- | --- |
| 1 **RATE** | 1/8, 1/16, 1/32 |
| 2 **GATE** | How long each step holds its channel open |
| 3 **LENGTH** | Steps (1 .. 32) |
| 4 **MOTION** | OFF (the lanes keep still), HALF, AS RECORDED, DOUBLE, BACKWARDS |

The SEQ and the motion are not saved with the sound.

## GLO

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO: the key and scale on a keyboard, the keys transposing the SEQ and the ARP by +2; KEY, SCALE, TEMPO and OCTAVE"> <img src="screenshots/glo2.png" width="320" alt="GLO 2: MIDI CH, SYNC, TRANSPOSE and STEPS"></p>

**KEY**, **SCALE** (48), **TEMPO**, **OCTAVE**; GLO again: **MIDI CH** (OMNI or 1–16), **SYNC** (AUTO: a MIDI clock leads
when there is one; INTERNAL), **TRANSPOSE** and **STEPS** (below). Every pitch in LARSEN goes through the scale: the
keys, the PITCH knobs, the SEQ, the ARP.

**TRANSPOSE.** On the GLO page (and only there) the keys don't play: they **transpose the SEQ and / or the ARP**. The
C in the middle of the keyboard (the 8th key) is no transposition; every key above or below moves the notes that many
steps of the scale up or down, so they stay in the scale. The keyboard on the screen shows how far (SEQ+ARP +2, say).
On GLO 2, knob 3 (**TRANSPOSE**) chooses what moves: **SEQ+ARP**, **SEQ** or **ARP**; knob 4 (**STEPS**) sets the
transposition by hand. The transposition is not saved: at power-on it is 0.

## The sounds

| | |
| --- | --- |
| **FIRST HOWL** | Clean, tame, played on the keys: one channel a key. |
| **GLASS ORGAN** | Fully tame, sharp bands, a slow attack: pure tones. |
| **THE EDGE** | A drone (FLOOR: DRONE) with the faders right at the edge and the LFO pushing them over and back. KEYS: ALL, in octaves. |
| **BAD CABLE** | Wild, colour and loops: it growls, clips and jumps. Faders 1 and 2 PAIRed. |
| **RING OF THREE** | RING routing: one loop through three wide bands, KEYS: ALL. It howls where they agree. |
| **SUBMARINE** | Low, long LOOPs (whole waves), glide, the echo returning into the desk. |
| **WASP NEST** | ALL routing, wild, the LFO throwing the LOOP lengths around at random. |
| **TIDE POOL** | A drone in a major spread, a chain, and an echo that keeps feeding the desk. |

## Safe for your ears

Whatever the loops do, the output goes through a DC blocker, a peak limiter and a soft ceiling at about −6 dB. The
sound check (`tests/sound_check.py`) drives every routing with all faders up, WILD full and the echo's RETURN full:
the peak stays under the ceiling. The HOME button blinks when a channel is in its saturator.

Feedback can still be **loud and piercing** at that level, especially high pitches with sharp bands: start with the
FM-1's volume low.

## MIDI

Notes in (on MIDI CH) play the keys; the keys go out. **CC 20, 21, 22**: the three faders. **CC 74**: TAME / WILD.
CC 7: the volume. Program change: the sound. Clock in: the tempo and the transport (SYNC AUTO).
