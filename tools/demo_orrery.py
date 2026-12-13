#!/usr/bin/env python3
"""IDMachine PULSE: ORRERY, the sizzle reel's song (not built into the firmware). 112 BPM, in song mode. The reel
alternates a card (a bar, the screen hidden, a drum fill under it) with a demo (the screen, the pattern written for
that feature), so what you hear is what is on the screen. No bell voices: BLIP leads, FOLDER for the LFOs,
RUBBER's bass, TOM's low tom (no glitch voices). tools/sizzle_orrery.py adds the tour; SEGMENTS is the reel's plan.

Patterns: 0 FULL, 1 FILL A, 2 TWO TRACKS, 3 FIVE TRACKS, 4 SPEEDS, 5 6 7 ENGINES (classic, FM drum, noise),
8 SHAPE, 9 LFOS, 10 PRESETS, 11 GEN, 12 BREAK, 13 BUILD, 14 FILL B, 15 INTRO."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

BPM = 112
# (key, card or demo, [(pattern, repeats)])
SEGMENTS = [("title", "card", [(15, 1)]),
            ("tracks", "card", [(1, 1)]), ("tracks", "demo", [(2, 1), (3, 1), (0, 1)]),
            ("speeds", "card", [(14, 1)]), ("speeds", "demo", [(4, 2)]),
            ("engines", "card", [(1, 1)]), ("engines", "demo", [(5, 1), (6, 1), (7, 1)]),
            ("shape", "card", [(14, 1)]), ("shape", "demo", [(8, 2)]),
            ("lfos", "card", [(1, 1)]), ("lfos", "demo", [(9, 3)]),
            ("presets", "card", [(14, 1)]), ("presets", "demo", [(10, 2)]),
            ("gen", "card", [(1, 1)]), ("gen", "demo", [(11, 2)]),
            ("chop", "card", [(14, 1)]), ("chop", "demo", [(11, 2)]),
            ("punch", "card", [(1, 1)]), ("punch", "demo", [(0, 4)]),
            ("songs", "card", [(14, 1)]), ("songs", "demo", [(12, 1), (13, 1), (0, 1)]),
            ("mixer", "card", [(1, 1)]), ("mixer", "demo", [(0, 3)]),
            ("more", "card", [(0, 1)]), ("end", "card", [(15, 2)])]


def chain():
    out = []
    for _, _, es in SEGMENTS:
        for p, r in es:
            if out and out[-1][0] == p:
                out[-1] = (p, out[-1][1] + r)
            else:
                out.append((p, r))
    return out


def starts():
    """each segment's first bar"""
    b, out = 0, []
    for k, kind, es in SEGMENTS:
        out.append((k, kind, b))
        b += sum(r for _, r in es)
    return out, b


def lfos_off(s, t):
    for j in (0, 1):
        s.lfo(t, j, depth=0)


def only(s, keep):
    for t in range(8):
        if t not in keep:
            s.hits(t, [])


def from_full(s, p):
    if s.pat != 0:                       # (HOME + the playing pattern's key reloads its slot: the edits lost)
        s.go(0)
    s.new_pattern(p)


def build():
    s = Song(bpm=BPM)
    s.delay(time=7, fb=36, tone=50, spread=24)       # 1/8D
    s.reverb(size=70, decay=56, damp=90, d2r=8)
    for t, snd in enumerate(["THUMP", "CRISP", "HATCL", "FMCHRD", "BLIP", "RUBBER", "TOM", "SINK"]):
        s.sound(t, snd)
    for t in range(8):
        s.ring(t, steps=16)
    for t, lv in enumerate([120, 106, 70, 82, 90, 98, 72, 100]):
        s.trig(t, level=lv)

    # ---- FULL (0)
    s.hits(0, [0, 3, 7, 10, 14])
    s.step(0, 7, vol=86)
    s.step(0, 14, vol=74)
    s.hits(1, [4, 9, 12, 15])
    s.step(1, 9, vol=40)
    s.step(1, 15, vol=46)
    s.fx(1, rev=18)
    s.hits(2, list(range(16)))
    for st in range(16):
        if st % 2 == 0:
            s.step(2, st, vol=58 if st % 4 == 0 else 74)
        else:
            s.step(2, st, vol=40)
    s.step_sound(2, 6, "HATOP")
    s.step_sound(2, 14, "HATOP")
    s.param(3, INDEX=24, DECAY=70)
    s.hits(3, [0, 6, 10])
    s.step(3, 6, pitch=-2)
    s.step(3, 10, pitch=-4)
    s.trig(3, semis=-12)
    s.fx(3, dly=16, rev=40)
    s.hits(4, [0, 3, 6, 8, 11, 14])
    for st, p in ((3, 3), (6, 7), (8, 10), (11, 7), (14, 3)):
        s.step(4, st, pitch=p)
    s.trig(4, semis=-12)
    s.fx(4, dly=40, rev=20)
    s.hits(5, [0, 3, 7, 10, 14])
    for st, p in ((7, 3), (10, -2), (14, 5)):
        s.step(5, st, pitch=p)
    s.hits(6, [13])                      # (the tom: one low hit before the turnaround)
    s.step(6, 13, vol=84, pitch=-5)
    s.hits(7, [0])

    # ---- FILL A (1): no lead, the snare rolling into the next bar
    from_full(s, 1)
    s.hits(4, [])
    s.hits(1, [4, 9, 12, 13, 14, 15])
    for st, v in ((12, 70), (13, 84), (14, 98), (15, 112)):
        s.step(1, st, vol=v, ratchet=2)
    # ---- FILL B (14): four on the floor, a tom fill, a triplet roll at the end
    from_full(s, 14)
    s.hits(4, [])
    s.hits(0, [0, 4, 8, 12])
    s.hits(1, [4, 12, 14, 15])
    s.step(1, 14, ratchet=3, vol=96)
    s.step(1, 15, ratchet=3, vol=118)
    s.hits(6, [10, 13])
    s.step(6, 10, vol=90)
    # ---- INTRO (15): the chord and the sub
    from_full(s, 15)
    only(s, (3, 7))
    s.hits(3, [0, 10])
    s.hits(7, [0, 10])
    s.step(7, 10, pitch=-4)
    # ---- TWO TRACKS (2), FIVE TRACKS (3); FULL is eight
    from_full(s, 2)
    only(s, (0, 7))
    from_full(s, 3)
    only(s, (0, 1, 2, 3, 7))
    # ---- SPEEDS (4): kick at 1, ticks 6 steps at 3/2, BLIP 7 at 3/4, TOM 5 at 1/2
    from_full(s, 4)
    only(s, (0, 2, 4, 6))
    s.hits(0, [0, 4, 8, 12])
    s.sound(2, "PIN")
    s.ring(2, steps=6)
    s.trk(2).lock.clear()                # (the firmware drops the step sounds past a ring's end)
    s.motion(2, speed="3/2")
    s.hits(2, [0, 2, 3, 5])
    for st in (0, 2, 3, 5):
        s.step(2, st, vol=96)
    s.ring(4, steps=7)
    s.motion(4, speed="3/4")
    s.hits(4, [0, 2, 3, 5])
    s.ring(6, steps=5)
    s.motion(6, speed="1/2")
    s.hits(6, [0, 3])
    s.step(6, 0, vol=100, pitch=0)
    s.step(6, 3, vol=100, pitch=0)
    # ---- ENGINES (5, 6, 7): one rhythm on T5: BLIP (classic), RUBBER (FM drum), SMEAR (noise); kick and hats under
    RH = [0, 2, 3, 6, 8, 10, 11, 14]
    PITCH = {2: 7, 3: 3, 6: 10, 10: 7, 11: 3, 14: 5}
    for p, snd, semis in ((5, "BLIP", -12), (6, "RUBBER", 12), (7, "SMEAR", 0)):
        from_full(s, p)
        only(s, (0, 2, 4))
        s.hits(0, [0, 4, 8, 12])
        for st in (0, 4, 8, 12):
            s.step(0, st, vol=96)
        s.hits(2, [2, 6, 10, 14])
        s.sound(4, snd)
        s.hits(4, RH)
        for st in RH:
            s.step(4, st, pitch=PITCH.get(st, 0))
        s.trig(4, semis=semis)
        s.fx(4, dly=0, rev=14)
    # ---- SHAPE (8): BUZZ's acid line on T6 under a low-pass; the drums
    from_full(s, 8)
    only(s, (0, 1, 2, 5))
    s.sound(5, "BUZZ")
    s.hits(5, [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, 15])
    for st, p in ((2, 12), (6, 10), (10, 7), (14, 12), (15, 3)):
        s.step(5, st, pitch=p)
    s.trig(5, semis=0)
    s.filt(5, kind="LP", cut=126, res=84)
    s.fx(5, dly=14, rev=8)
    # ---- LFOS (9): FOLDER on every 16th; LFO 1 a sine on FOLD (a bar), LFO 2 a sine on DECAY (two bars)
    from_full(s, 9)
    only(s, (0, 1, 2, 4))
    s.sound(4, "FOLDER")
    s.hits(4, list(range(16)))
    for st, p in enumerate([0, 0, 12, 0, 3, 0, 10, 0, 0, 0, 12, 0, 7, 0, 5, 3]):
        s.step(4, st, pitch=p, vol=62 if st % 4 else 72)   # (FOLD wide open is loud: kept with the rest)
    s.trig(4, semis=0)
    s.fx(4, dly=18, rev=12)
    s.lfo(4, 0, shape="SINE", rate=0, depth=62, dest="K1")
    s.lfo(4, 1, shape="SINE", rate=-1, depth=56, dest="K4")
    # ---- PRESETS (10): T5 from PLATE (never heard: the first flip is before its first hit) on the eighths
    from_full(s, 10)
    only(s, (0, 1, 2, 4))
    s.sound(4, "PLATE")
    s.hits(4, [2, 3, 4, 6, 8, 10, 11, 12, 14])
    for st, p in ((3, 0), (6, 3), (8, 0), (11, 7), (14, 5)):
        s.step(4, st, pitch=p)
    s.trig(4, semis=0)
    s.fx(4, dly=10, rev=10)
    # ---- GEN (11): BLIP on every 16th for GEN's pitches; the drums, RUBBER
    from_full(s, 11)
    only(s, (0, 1, 2, 4, 5))
    s.hits(4, list(range(16)))
    for st in (3, 6, 8, 11, 14):
        s.step(4, st, pitch=0)
    for st in range(1, 16, 2):
        s.step(4, st, vol=80)
    s.hits(5, [0, 10])
    # ---- BREAK (12): half time, the chord, RUBBER and the sub
    from_full(s, 12)
    only(s, (0, 1, 2, 3, 5, 7))
    s.hits(0, [0])
    s.hits(1, [8])
    s.hits(2, [0, 4, 8, 12])
    s.hits(5, [0])
    # ---- BUILD (13): four on the floor, the snare on every 16th rising and rolling, the hats on 16ths
    from_full(s, 13)
    only(s, (0, 1, 2, 5))
    s.hits(0, [0, 4, 8, 12])
    s.hits(1, list(range(16)))
    for st in range(16):
        s.step(1, st, vol=40 + st * 5, ratchet=2 if st >= 12 else None)
    s.hits(5, [0, 4, 8, 12])

    s.go(0)                              # (from 13: pattern 0 stored when 13 was copied from it)
    s.verify()
    s.chain(chain())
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
    _, bars = starts()
    s.a("wav orrery.wav", "tap PLAY", f"wait {int(bars * 240000 / BPM)}", "tap PLAY", "wait 3000", "wavstop")
    s.write(os.path.join(os.path.dirname(__file__), "demo_orrery.txt"))
