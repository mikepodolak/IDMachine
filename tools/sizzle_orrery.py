#!/usr/bin/env python3
"""The sizzle reel's run: ORRERY built and saved (tools/demo_orrery.py), then played while the instrument is driven
through its features, two bars each, a shot every 33 ms. Writes the host script to stdout; CAP in the composer."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_orrery import build, BPM

s = build()
BAR = 240000.0 / BPM
ev = []                                  # (ms, [commands])


def cmds(fn):
    """the commands fn makes through the Song (its state kept), not appended"""
    keep, s.L = s.L, []
    fn()
    out, s.L = s.L, keep
    return out


def at(bar, x16, *c):
    ev.append((bar * BAR + x16 * BAR / 16, list(c)))


def go(t, ctx, page=None):
    def f():
        s.sel(t)
        s.go_ctx(ctx, page)
    return cmds(f)


def keyhold(k, ms):
    return [f"key w{k} down 100", f"wait {ms}", f"key w{k} up"]


# 0-1 orbits (title). 2-3 SEQ: KALIMB's ring of 7. 4-5 its MOTION (3/4)
at(2, 0, *go(4, "SEQ", 0))
at(4, 0, *go(4, "SEQ", 1))
# 6-7 EDIT on T4 (FMCHRD, the FM engine): INDEX up and back
at(6, 0, *go(3, "EDIT", 0))
for i in range(10):
    at(6, 3 + i, "spin K3 3")
for i in range(10):
    at(7, 2 + i, "spin K3 -3")
# 8-9 ENV FILTER on T6 (AIR): the cutoff down and back
at(8, 0, *go(5, "ENV", 1))
for i in range(10):
    at(8, 3 + i, "spin K2 -4")
for i in range(10):
    at(9, 2 + i, "spin K2 4")
# 10-11 LFO 1 on T3 (PIN: S+H on DECAY)
at(10, 0, *go(2, "LFO", 0))
# 12-13 presets: T7's families (SEL + PRESET), then undone
at(12, 0, *go(6, "HOME", 0), "press SEL")
for i in range(5):
    at(12, 2 + i * 5, "spin PRESET 1")
at(13, 12, "release SEL")
at(13, 14, "tap OCT-")
# 14-15 GEN on T3: HITS, LOCK 100, RANGE 70
at(14, 0, *cmds(lambda: s.sel(2)), "tap ARP", "wait 10", "spin K3 1", "spin K1 50", "spin K4 35")
s.ctx = "GEN"
# 16-17 CHOP: keys held
at(16, 0, *keyhold(4, int(BAR / 2)))
at(16, 8, "key w8 down 100", "key w11 down 100")
at(16, 15, "key w11 up", "key w8 up")
at(17, 0, "key w0 down 100", "key w3 down 100")
at(17, 7, "key w3 up", "key w0 up")
at(17, 8, *keyhold(12, int(BAR / 3)))
# 18-19 PUNCH (GEN off again)
at(18, 0, "spin K3 -1", *go(2, "FX", 3))
at(18, 4, *keyhold(1, int(BAR / 4)))
at(18, 12, *keyhold(10, int(BAR / 4)))
at(19, 4, *keyhold(4, int(BAR / 8)))
at(19, 10, *keyhold(15, int(BAR / 3)))
# 20-21 SONG. 22-23 MIXER
at(20, 0, *go(2, "HOME", 4))
at(22, 0, *go(2, "HOME", 2))
# 24-25 user sounds: T1's kept, the USER page
at(24, 0, *go(0, "HOME", 2), "press SEL", "tap SAVE", "release SEL", "tap GLO", "wait 10", *["spin SELECT 1"] * 5,
   "wait 5", "expect page 5")
# 26-27 MIDI
at(26, 0, *["spin SELECT -1"] * 4, "wait 5", "expect page 1")
# 28-31 orbits, the end card
s.ctx = "GLO"
at(28, 0, *go(0, "HOME", 0), "wait 5", "expect page 0")
END = 31.6 * BAR
ev.sort(key=lambda e: e[0])
L = s.L + ["wav sizzle.wav", "tap PLAY"]
t = 0.0
f = 0
ei = 0
while t < END:
    while ei < len(ev) and ev[ei][0] <= t:
        L += ev[ei][1]
        ei += 1
    L.append(f"shot f{f:05d}.png")
    f += 1
    L.append("wait 33")
    t += 33
L += ["tap PLAY", "wait 3000", "wavstop"]
print("\n".join(L))
