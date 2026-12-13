#!/usr/bin/env python3
"""IDMachine PULSE: ORRERY, the sizzle reel's song (not built into the firmware). 92 BPM, a song in song mode whose
every chain entry is written for the feature the reel shows over it, so what you hear is what is on the screen:
the intro then all eight tracks, four rings at four speeds, one rhythm on the three engines, an acid line for the
filter, a kalimba line for two LFOs, a lead for the presets, a pluck for GEN, a break and a build for the song page.
tools/sizzle_orrery.py adds the tour on top.

Patterns: 0 FULL, 1 INTRO, 2 SPEEDS, 3 ENGINES, 4 SHAPE, 5 LFOS, 6 PRESETS, 7 GEN, 8 BREAK, 9 BUILD."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

BPM = 92
CHAIN = [(1, 2), (0, 2), (2, 2), (3, 2), (4, 2), (5, 3), (6, 2), (7, 4), (0, 2), (8, 1), (9, 1), (0, 7), (1, 3)]


def lfos_off(s, t):
    for j in (0, 1):
        s.lfo(t, j, depth=0)


def build():
    s = Song(bpm=BPM)
    s.delay(time=7, fb=40, tone=48, spread=24)       # 1/8D
    s.reverb(size=86, decay=70, damp=90, d2r=10)
    for t, snd in enumerate(["THUMP", "SNAP", "HATCL", "FMCHRD", "KALIMB", "AIR", "CHIME", "SINK"]):
        s.sound(t, snd)
    for t in range(8):
        s.ring(t, steps=16)
    for t, lv in enumerate([118, 100, 74, 88, 96, 80, 92, 106]):
        s.trig(t, level=lv)

    # ---- FULL (0): all eight
    s.hits(0, [0, 7, 10])
    s.step(0, 7, vol=70)
    s.hits(1, [4, 12, 15])
    s.step(1, 15, vol=44)
    s.fx(1, rev=26)
    s.hits(2, [0, 2, 4, 6, 8, 10, 12, 14])
    for st in (0, 4, 8, 12):
        s.step(2, st, vol=56)
    s.step_sound(2, 6, "PIN")
    s.step_sound(2, 14, "DUST")
    s.param(3, INDEX=18, DECAY=116)
    s.hits(3, [0, 10])
    s.step(3, 10, pitch=-4)
    s.trig(3, semis=-12)
    s.fx(3, dly=18, rev=56)
    s.ring(4, steps=7)
    s.motion(4, speed="3/4")
    s.hits(4, [0, 2, 3, 5])
    for st, p in ((2, 3), (3, 7), (5, 10)):
        s.step(4, st, pitch=p)
    s.fx(4, dly=50, rev=30)
    s.lfo(4, 0, shape="SINE", rate=-2, depth=36, dest="PAN")
    s.hits(5, [0, 8])
    s.amp(5, decay=110)
    s.filt(5, kind="LP", cut=70, res=40)
    s.lfo(5, 0, shape="TRI", rate=-1, depth=30, dest="CUT")
    s.ring(6, steps=5)
    s.motion(6, speed="1/2")
    s.hits(6, [0, 3])
    s.step(6, 0, vol=60)
    s.step(6, 3, vol=48, pitch=5)
    s.fx(6, rev=36)
    s.hits(7, [0, 10])
    s.step(7, 10, pitch=-4)

    # ---- INTRO (1): the chord, the kalimba, AIR, the sub; no drums, no chime
    s.new_pattern(1)
    for t in (0, 1, 2, 6):
        s.hits(t, [])

    # ---- SPEEDS (2): four rings, four speeds: kick 1, ticks 3/2 (6 steps), kalimba 3/4 (7), chime 1/2 (5)
    s.go(0)
    s.new_pattern(2)
    for t in (1, 3, 5, 7):
        s.hits(t, [])
    s.hits(0, [0, 4, 8, 12])
    s.step(0, 4, vol=80)
    s.step(0, 12, vol=80)
    s.sound(2, "PIN")
    s.ring(2, steps=6)
    s.trk(2).lock.clear()                # (the firmware drops the step sounds past a ring's end)
    s.motion(2, speed="3/2")
    s.hits(2, [0, 2, 3, 5])
    s.step(2, 3, vol=60)
    s.step(6, 0, vol=80)
    s.step(6, 3, vol=70)

    # ---- ENGINES (3): one rhythm, three engines, the 16 steps at 1/2 (two bars): classic (KOTO) on steps 0..3,
    # FM DRUM (TINE) on 4..7, NOISE2 (SMEAR) on 8..11, all three on 12..15; the kick on the half bars
    s.go(0)
    s.new_pattern(3)
    for t in (1, 2, 3, 7):
        s.hits(t, [])
    s.hits(0, [0, 8])
    s.step(0, 8, vol=72)
    for t, snd, base in ((4, "KOTO", 0), (5, "TINE", 4), (6, "SMEAR", 8)):
        s.sound(t, snd)
        lfos_off(s, t)
        s.ring(t, steps=16)
        s.motion(t, speed="1/2")
        s.hits(t, [base, base + 1, base + 3, 12, 13, 15])
        for b in (base, 12):
            s.step(t, b + 1, pitch=7)
            s.step(t, b + 3, pitch=3)
    s.filt(5, kind="OFF")
    s.fx(4, dly=0, rev=20)
    s.fx(6, rev=20)

    # ---- SHAPE (4): BUZZ's acid line under a low-pass, the drums and the sub
    s.go(0)
    s.new_pattern(4)
    for t in (2, 3, 4, 6):
        s.hits(t, [])
    s.sound(5, "BUZZ")
    lfos_off(s, 5)
    s.hits(5, [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, 15])
    for st, p in ((2, 12), (6, 10), (10, 7), (14, 12), (15, 3)):
        s.step(5, st, pitch=p)
    s.filt(5, kind="LP", cut=126, res=80)
    s.fx(5, dly=16, rev=10)

    # ---- LFOS (5): KALIMB on every 16th; LFO 1 a sine on TONE (a bar), LFO 2 a sine on MATTER (two bars)
    s.go(0)
    s.new_pattern(5)
    for t in (3, 5, 6):
        s.hits(t, [])
    s.hits(1, [12])
    s.ring(4, steps=16)
    s.motion(4, speed="1")
    s.hits(4, list(range(16)))
    for st, p in enumerate([0, 3, 7, 10, 12, 10, 7, 3, 0, 3, 7, 12, 15, 12, 10, 7]):
        if p:
            s.step(4, st, pitch=p)
    s.lfo(4, 0, shape="SINE", rate=0, depth=60, dest="K2")
    s.lfo(4, 1, shape="SINE", rate=-1, depth=60, dest="K1")
    s.fx(4, dly=20, rev=24)

    # ---- PRESETS (6): a lead on the eighths for SEL + PRESET to carry through the families; kick, hats, sub
    s.go(0)
    s.new_pattern(6)
    for t in (1, 3, 5, 6):
        s.hits(t, [])
    s.sound(4, "CLAP")
    lfos_off(s, 4)
    s.ring(4, steps=16)
    s.motion(4, speed="1")
    s.hits(4, [0, 2, 3, 4, 6, 8, 10, 11, 12, 14])
    for st, p in ((3, 7), (6, 3), (11, 10), (14, 5)):
        s.step(4, st, pitch=p)
    s.fx(4, dly=12, rev=16)

    # ---- GEN (7): PLUCK on every 16th for GEN to write its pitches; kick, snare, hats, sub
    s.go(0)
    s.new_pattern(7)
    for t in (3, 5, 6):
        s.hits(t, [])
    s.sound(4, "PLUCK")
    lfos_off(s, 4)
    s.ring(4, steps=16)
    s.motion(4, speed="1")
    s.hits(4, list(range(16)))
    for st in range(1, 16, 2):
        s.step(4, st, vol=76)
    s.fx(4, dly=24, rev=20)

    # ---- BREAK (8): half time, the chord and the kalimba in the open
    s.go(0)
    s.new_pattern(8)
    s.hits(0, [0])
    s.hits(1, [8])
    s.hits(2, [0, 4, 8, 12])
    s.hits(6, [])
    s.hits(7, [0])

    # ---- BUILD (9): four on the floor, SNAP on every 16th rising, rolling at the end, the hats on 16ths
    s.go(0)
    s.new_pattern(9)
    s.hits(0, [0, 4, 8, 12])
    s.hits(1, list(range(16)))
    for st in range(16):
        s.step(1, st, vol=40 + st * 5, ratchet=2 if st >= 12 else None)
    s.hits(2, list(range(16)))
    for t in (3, 4, 6):
        s.hits(t, [])
    s.hits(7, [0])

    s.go(0)
    s.verify()
    s.chain(CHAIN)
    # saved into slot 1, then back HOME, T1
    s.a("tap GLO")
    s.w(80)
    s.a("expect page 0")
    s.a("key w1 down 100")
    s.w(50)
    s.a("key w1 up")
    s.w(120)
    s.a("expect songslot 1")
    s.a("tap HOME")
    s.w(60)
    s.go_ctx("HOME", 0)
    s.sel(0)
    return s


if __name__ == "__main__":
    s = build()
    bars = sum(r for _, r in CHAIN)
    s.a("wav orrery.wav", "tap PLAY", f"wait {int(bars * 240000 / BPM)}", "tap PLAY", "wait 3000", "wavstop")
    s.write(os.path.join(os.path.dirname(__file__), "demo_orrery.txt"))
