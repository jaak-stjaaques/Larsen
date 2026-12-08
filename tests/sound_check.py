#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""LARSEN's sound check: the desk on the computer (the host build), driven through the FM-1's panel.

  python3 tests/sound_check.py            everything
  python3 tests/sound_check.py --quick    fewer notes

  PITCH     single keys from C2 to C6 on FIRST HOWL: the howl's pitch against the note (cents), and the screen's
            own reading of it. A feedback loop never sits exactly on the note; it must sit near it.
  EDGE      the same key with the faders under the edge (no howl, only the strike ringing out) and over it (a howl)
  SOUNDS    every factory sound: a phrase of notes and a chord, then silence. LEVEL (RMS while it plays), PEAK, CLICK,
            DC, and the TAIL: how loud it still is 3 s after the keys (the drones are allowed to go on)
  WORST     every routing, the faders all the way up, WILD all the way, the echo's RETURN full: the limiter must hold
A scenario FAILS when PEAK > 17500 (the soft ceiling sits at 16000), a CLICK is suspect (> 14), the DC > 300, a pitch
is off by more than 35 cents, the edge is not where it should be, or a sound with FLOOR 0 does not fall silent.
The WAVs: build/host/check/."""
import array
import math
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
BIN = OUT / "dinghy"
FS = 44100

OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC = range(14)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
FACTORY = ["FIRST HOWL", "GLASS ORGAN", "THE EDGE", "BAD CABLE", "RING OF THREE", "SUBMARINE", "WASP NEST", "TIDE POOL"]
DRONES = {"THE EDGE", "TIDE POOL", "RING OF THREE"}   # FLOOR > 0: they go on without a key


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"',
                    "-Ifirmware/hal", "-Ifirmware/src", "-Ifirmware/gen", "-o", str(BIN), "firmware/src/dinghy.c"],
                   cwd=ROOT, check=True)


def run(name, lines, end):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join(lines + [f"{end} end"]) + "\n")
    r = subprocess.run([str(BIN), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True, text=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        a = array.array("h", w.readframes(w.getnframes()))
    return a[0::2], r.stdout


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if x else 0.0


def db(v):
    return 20 * math.log10(max(v, 1e-9) / 32767)


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)]


def freq(x):
    """the frequency by upward zero crossings (interpolated), over a stretch of steady sound"""
    m = sum(x) / len(x)
    x = [v - m for v in x]
    cr = []
    for i in range(1, len(x)):
        if x[i - 1] < 0 <= x[i]:
            cr.append(i - 1 + (-x[i - 1]) / (x[i] - x[i - 1]))
    if len(cr) < 4:
        return 0.0
    return FS * (len(cr) - 1) / (cr[-1] - cr[0])


def click(x):
    """the sharpest jump between samples against the local loudness (high: a click)"""
    worst = 0.0
    step = 2048
    for s in range(0, len(x) - step, step):
        block = x[s:s + step]
        r = rms(block)
        if r < 200:
            continue
        j = max(abs(block[i] - 2 * block[i - 1] + block[i - 2]) for i in range(2, len(block)))
        worst = max(worst, j / r)
    return worst


fails = []


def check(cond, what):
    if not cond:
        fails.append(what)
        print("   FAIL:", what)


def preset(n):
    """from the boot sound to factory sound n"""
    return [f"60 enc {E_PRE} -20"] + ([f"80 enc {E_PRE} {n}"] if n else [])


def pitch_test(quick):
    print("== PITCH: single keys on FIRST HOWL (key, the note, the howl, cents off, the screen's reading)")
    notes = [0, 7, 14, 21] if quick else list(range(0, 27, 2))
    worst = 0.0
    for octv in ([-1, 0, 1, 2] if not quick else [-1, 1]):
        for k in notes:
            midi = 53 + 12 * octv + k
            if midi < 36 or midi > 96:
                continue
            lines = preset(0) + [f"100 btn {GLO}", f"200 enc {K2} -1", f"250 enc {K4} {octv}", f"300 btn {HOME}",
                                 f"500 keys {1 << k:#x}", "3000 shot", "3100 keys 0"]
            a, log = run(f"pitch_{midi}", lines, 3400)
            f = freq(seg(a, 1.6, 3.0))
            want = 440 * 2 ** ((midi - 69) / 12)
            cents = 1200 * math.log2(f / want) if f else 9999
            worst = max(worst, abs(cents))
            print(f"   {midi:3d} want {want:7.1f} Hz  howls {f:7.1f} Hz  {cents:+6.1f} cents")
            check(abs(cents) < 35, f"pitch {midi}: {cents:+.1f} cents")
    print(f"   worst {worst:.1f} cents")


def edge_test():
    print("== EDGE: C4 with the faders at 40 (under the edge) and at 60 (over)")
    res = {}
    for fader in (40, 60):
        d = fader - 58
        lines = preset(0) + [f"100 enc {K1} {d}", f"110 enc {K2} {d}", f"120 enc {K3} {d}", "500 keys 0x80", "3000 keys 0"]
        a, _ = run(f"edge_{fader}", lines, 3200)
        res[fader] = rms(seg(a, 2.0, 2.9))
        print(f"   fader {fader}: {db(res[fader]):6.1f} dB")
    check(res[40] < 30, f"under the edge it should be silent after the strike ({db(res[40]):.1f} dB)")
    check(res[60] > 1500, f"over the edge it should howl ({db(res[60]):.1f} dB)")


def sound_scenario(i, name):
    lines = preset(i) + ["400 keys 0x80", "900 keys 0", "1000 keys 0x800", "1500 keys 0", "1600 keys 0x4000",
                         "2100 keys 0", "2200 keys 0x4880", "4500 keys 0"]
    a, _ = run(f"sound_{i}", lines, 8000)
    play = seg(a, 0.5, 4.5)
    lv, pk = rms(play), max(abs(v) for v in a)
    dc = abs(sum(play) / len(play))
    cl = click(seg(a, 0.3, 7.9))
    tail = rms(seg(a, 7.5, 8.0))
    print(f"   {name:14s} level {db(lv):6.1f} dB  peak {pk:5d}  click {cl:5.1f}  dc {dc:5.0f}  tail {db(tail):6.1f} dB")
    check(pk <= 17500, f"{name}: peak {pk}")
    check(cl < 14, f"{name}: click {cl:.1f}")
    check(dc < 300, f"{name}: DC {dc:.0f}")
    check(lv > 300, f"{name}: too quiet ({db(lv):.1f} dB)")
    if name not in DRONES:
        check(tail < 60, f"{name}: does not fall silent ({db(tail):.1f} dB)")


def worst_test():
    print("== WORST: every routing, faders 100, WILD 100, the echo's RETURN, FEEDBACK and MIX full")
    for r in range(6):
        lines = preset(3) + [f"100 enc {K1} 60", f"110 enc {K2} 60", f"120 enc {K3} 60", f"130 enc {K4} 60",
                             f"140 enc {E_ALG} -10", f"150 enc {E_ALG} {r}", f"200 btn {FX}", f"300 enc {K2} 60",
                             f"310 enc {K3} 60", f"320 enc {K4} 60", "500 keys 0x4880", "1500 btn 3", "2500 keys 0x1",
                             "4000 keys 0"]
        a, _ = run(f"worst_{r}", lines, 5000)
        pk = max(abs(v) for v in a)
        lv = rms(seg(a, 1.0, 4.0))
        dc = abs(sum(seg(a, 1.0, 4.0)) / (3 * FS))
        print(f"   routing {r}: level {db(lv):6.1f} dB  peak {pk:5d}  dc {dc:5.0f}")
        check(pk <= 17500, f"worst routing {r}: peak {pk}")
        check(dc < 600, f"worst routing {r}: DC {dc:.0f}")


def main():
    quick = "--quick" in sys.argv
    build()
    pitch_test(quick)
    edge_test()
    print("== SOUNDS: every factory sound (a phrase, a chord, then 3.5 s of nothing)")
    for i, name in enumerate(FACTORY):
        sound_scenario(i, name)
    worst_test()
    print("SOUND CHECK PASSED" if not fails else f"SOUND CHECK FAILED ({len(fails)})")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
