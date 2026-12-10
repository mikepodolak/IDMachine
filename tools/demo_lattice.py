#!/usr/bin/env python3
"""IDMachine PULSE demo song 3, LATTICE (0.23): the new voices, quick and broken. 136 BPM, every part on the 16th
grid. SUBTIK's broken kick, EDGE's rimshots and ghosts, HATCL in 16ths (chance, accents, its decay on an S+H), PRISM
stabs into the delay (their FM index on an LFO), METTIK pings, BITTIK zips, TOM fills at each phrase's end, ABYSS
under the downbeats. Writes tools/demo_lattice.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=136)
s.delay(time=6, fb=44, tone=60, spread=10)          # dotted 1/8, dark, narrow
s.reverb(size=70, decay=60, damp=80, d2r=8)
for t, snd in enumerate(["SUBTIK", "EDGE", "HATCL", "PRISM", "TOM", "BITTIK", "METTIK", "ABYSS"]):
    s.sound(t, snd)
for t in range(8):
    s.ring(t, steps=16)
s.hits(0, [])

# --- A: the intro. The hats, METTIK's pings, PRISM's stabs
s.hits(2, list(range(16)))
for st in (0, 4, 8, 12):
    s.step(2, st, vol=64)
s.motion(2, chance=112)
s.lfo(2, 0, shape="S+H", rate=5, depth=20, dest="P:DECAY")
s.trig(2, level=68)
s.hits(6, [5, 9])
s.step(6, 9, pitch=7)
s.trig(6, level=80)
s.pan(6, pan=6)
s.hits(3, [0, 10])
s.step(3, 10, pitch=-2, cond="1:2")
s.param(3, DECAY=96)
s.lfo(3, 0, shape="SINE", rate=-2, depth=22, dest="P:INDEX")
s.fx(3, dly=50, rev=24)
s.trig(3, semis=-7, level=124)

# --- B: the groove. SUBTIK broken, EDGE's backbeat and ghosts, BITTIK's zips, TOM's fill, ABYSS
s.new_pattern(1)
s.hits(0, [0, 6, 10])
s.trig(0, level=127)
s.param(0, NOISE=30, DECAY=64)
s.hits(1, [4, 7, 12, 14])
s.step(1, 7, vol=60, chance=80)
s.step(1, 14, vol=56, chance=64)
s.trig(1, level=112)
s.hits(5, [3, 11])
s.step(5, 11, chance=70)
s.trig(5, level=70)
s.pan(5, pan=-6)
s.hits(4, [13, 14, 15])
for st, p in ((13, 0), (14, -3), (15, -5)):
    s.step(4, st, pitch=p if p else None, cond="4:4")
s.trig(4, level=108)
s.hits(7, [0, 10])
s.step(7, 10, cond="2:2", vol=96)
s.trig(7, level=127)

# --- C: the variation. The kick pushes, the fill every second bar, the zips denser, the stabs open
s.new_pattern(2)
s.hits(0, [0, 3, 6, 10, 13])
s.step(0, 3, vol=80)
s.step(0, 13, vol=88)
for st in (13, 14, 15):
    s.step(4, st, cond="2:2")
s.hits(5, [3, 7, 11, 15])
s.param(3, INDEX=44)
s.step(2, 15, ratchet=2)

# --- D: the break. From the groove: kick, rims and zips out; the hats thinned, the stabs in the reverb; ABYSS on 1
s.go(1)
s.new_pattern(3)
s.hits(0, [])
s.hits(1, [12])
s.hits(5, [])
s.motion(2, chance=84)
s.fx(3, rev=60, dly=60)

s.verify()
s.chain([(0, 2), (1, 4), (2, 4), (3, 2), (2, 4)])
s.save_and_render("lattice.wav", 16 * 240 / 136 + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_lattice.txt"))
