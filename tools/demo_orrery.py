#!/usr/bin/env python3
"""IDMachine PULSE: ORRERY, the sizzle reel's song (not built into the firmware). Slow and spacious so the screens can
be read: 92 BPM, rings at their own slower speeds (KALIMB's 7 at 3/4, CHIME's 5 at 1/2), slow LFOs, the PUNCH
effects played by hand in the reel only. Melancholy chord tones (FMCHRD), a kalimba line, a broken kick, SNAP's
backbeat, PIN's ticks, AIR's filtered breath, SINK under it.
Song() commands, the chain, saved into slot 1; tools/sizzle.py adds the tour after it."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

BPM = 92


def build():
    s = Song(bpm=BPM)
    s.delay(time=7, fb=46, tone=48, spread=24)       # 1/8D
    s.reverb(size=92, decay=78, damp=90, d2r=10)
    for t, snd in enumerate(["THUMP", "SNAP", "PIN", "FMCHRD", "KALIMB", "AIR", "CHIME", "SINK"]):
        s.sound(t, snd)
    for t in range(8):
        s.ring(t, steps=16)
    s.hits(0, [])
    s.ring(4, steps=7)
    s.motion(4, speed="3/4")
    s.ring(6, steps=5)
    s.motion(6, speed="1/2")

    # ---- A (0): the intro. FMCHRD's chords, the kalimba's seven, CHIME's five, AIR breathing
    s.param(3, INDEX=18, DECAY=116)
    s.hits(3, [0, 10])
    s.step(3, 10, pitch=-4)
    s.step_param(3, 10, INDEX=26)
    s.trig(3, semis=-12, level=88)
    s.fx(3, dly=18, rev=60)
    s.lfo(3, 0, shape="TRI", rate=-3, depth=18, dest="P:INDEX")
    s.hits(4, [0, 2, 3, 5])
    for st, p in ((2, 3), (3, 7), (5, 10)):
        s.step(4, st, pitch=p)
    s.step(4, 5, cond="1:2")
    s.trig(4, level=86)
    s.fx(4, dly=56, rev=34)
    s.lfo(4, 0, shape="SINE", rate=-2, depth=40, dest="PAN")
    s.hits(6, [0, 3])
    s.step(6, 3, pitch=5)
    s.trig(6, level=70)
    s.fx(6, rev=70)
    s.hits(5, [0, 8])
    s.amp(5, decay=110)
    s.filt(5, kind="LP", cut=70, res=40)
    s.lfo(5, 0, shape="TRI", rate=-1, depth=30, dest="CUT")
    s.trig(5, level=62)

    # ---- B (1): the groove. A broken kick, SNAP's backbeat with a ghost, PIN's ticks, SINK
    s.new_pattern(1)
    s.hits(0, [0, 7, 10])
    s.step(0, 7, vol=70, cond="NOT 1ST")
    s.trig(0, level=118)
    s.hits(1, [4, 12, 15])
    s.step(1, 15, vol=44, cond="2:2")
    s.trig(1, level=100)
    s.fx(1, rev=30)
    s.hits(2, [2, 6, 9, 10, 14])
    s.step_sound(2, 9, "DUST")
    s.step_sound(2, 14, "HATCL")
    s.step(2, 10, vol=52)
    s.trig(2, level=78)
    s.lfo(2, 0, shape="S+H", rate=2, depth=20, dest="P:DECAY")
    s.hits(7, [0, 10])
    s.step(7, 10, pitch=-4)
    s.trig(7, level=104)

    # ---- B2 (2): the kick pushed, a roll into four, the kalimb up a fourth on some bars
    s.new_pattern(2)
    s.hits(0, [0, 7, 10, 13])
    s.step(0, 13, cond="4:4", vol=80)
    s.hits(1, [4, 12, 14, 15])
    s.step(1, 15, ratchet=3, cond="4:4")
    s.hits(2, [2, 3, 6, 9, 10, 11, 14])
    s.step(2, 3, vol=46)
    s.step(2, 11, vol=46)
    s.step(4, 0, pitch=5, cond="2:2")

    # ---- C (3): the break. The chords, the kalimba, CHIME; one kick
    s.new_pattern(3)
    s.hits(0, [0])
    s.hits(1, [])
    s.hits(2, [6, 14])
    s.hits(7, [0])

    s.verify()
    s.chain([(0, 4), (1, 8), (2, 8), (3, 2), (2, 6), (0, 4)])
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
    s.a("wav orrery.wav", "tap PLAY", f"wait {int(32 * 240000 / BPM)}", "tap PLAY", "wait 3000", "wavstop")
    s.write(os.path.join(os.path.dirname(__file__), "demo_orrery.txt"))
