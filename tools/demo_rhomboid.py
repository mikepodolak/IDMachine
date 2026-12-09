#!/usr/bin/env python3
"""IDMachine PULSE demo song 2, RHOMBOID: machine funk in the spirit of mid-90s Autechre. 96 BPM, D minor-ish.
Metal and FM-tom chatter on 11- and 13-step rings (the toms' pitch an S+H), a dry swung kick, a crushed snare with
ghost rolls on alternate loops, a filter-swept bass, a sparse FM bell motif in a long dark reverb.
Writes tools/demo_rhomboid.txt (the simulator script; see tools/demo_song.py for the rest of the way)."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=96)
s.delay(time=7, fb=70, tone=50, spread=110)          # 1/8D, dark, wide
s.reverb(size=110, decay=92, damp=72, d2r=30)
for t, snd in enumerate(["THUD", "SNAP", "CLANK", "FMTOM", "FMBELL", "METHAT", "BITROT", "BLOOP"]):
    s.sound(t, snd)

# --- A1: the intro. Clank (11 steps), toms (13, at 3/2), hats, the bell motif
s.hits(0, [])
s.ring(2, steps=11, warp=88)
s.hits(2, [0, 3, 7])
s.fx(2, dly=50, rev=20)
s.lfo(2, 0, shape="S+H", rate=3, depth=40, dest="PAN")
s.trig(2, level=84)
s.ring(3, steps=13)
s.hits(3, [0, 2, 5, 8, 10])
s.motion(3, speed="3/2")
s.lfo(3, 0, shape="S+H", rate=4, depth=18, dest="PITCH")
s.fx(3, rev=30)
s.trig(3, level=78)
s.hits(5, [2, 6, 9, 13, 14])
s.ring(5, warp=40)
s.motion(5, chance=104)
s.fx(5, dly=20)
s.pan(5, pan=20)
s.trig(5, level=70)
s.ring(4, steps=16)
s.hits(4, [0, 6, 11])
s.step(4, 6, pitch=-2)
s.step(4, 11, pitch=3)
s.step(4, 14, pitch=7, chance=60)
s.fx(4, dly=30, rev=84)
s.lfo(4, 0, shape="DRIFT", rate=-2, depth=30, dest="K2")
s.trig(4, level=90)

# --- A2: the groove. Kick, the crushed snare with its ghosts, the bass
s.new_pattern(1)
s.ring(0, warp=76)
s.hits(0, [0, 3, 10])
s.step(0, 14, chance=64)
s.hits(1, [4, 12])
s.step(1, 7, vol=50, chance=72)
s.step(1, 15, vol=62, ratchet=2, cond="1:2")
s.fx(1, rev=30, bits=50)
s.trig(1, level=96)
s.trig(7, semis=-12)
s.ring(7, steps=16)
s.hits(7, [0, 3, 8, 11])
s.step(7, 8, pitch=-2)
s.step(7, 11, pitch=3)
s.step(7, 14, pitch=-5, chance=70)
s.filt(7, kind="LP", cut=60, res=44, drive=30)
s.lfo(7, 0, shape="TRI", rate=-1, depth=30, dest="CUT")
s.fx(7, bits=24)
s.trig(7, level=100)

# --- A3: the variation. The bit-rot texture (9 steps, 2/3), hats breathing, toms faster, the snare's roll
s.new_pattern(2)
s.ring(6, steps=9)
s.hits(6, [0, 4])
s.motion(6, speed="2/3")
s.fx(6, bits=40, dly=30)
s.lfo(6, 0, shape="S+H", rate=3, depth=56, dest="PAN")
s.trig(6, level=74)
s.lfo(5, 0, shape="TRI", rate=-1, depth=26, dest="FILL")
s.motion(3, speed="4/3")
s.ring(2, warp=100)
s.step(1, 12, ratchet=3, cond="2:2")
s.hits(0, [0, 3, 7, 10])
s.step(0, 14, chance=64)

# --- A4: the break. From the groove, the kick and snare out, the bass thinned, the bell up into the reverb
s.go(1)
s.new_pattern(3)
s.hits(0, [])
s.hits(1, [12])
s.fx(1, rev=90)
s.hits(7, [0, 8])
s.fx(4, rev=110, dly=46)
s.trig(4, level=100)
s.motion(3, speed="1")

s.verify()
s.chain([(0, 2), (1, 4), (2, 4), (3, 2), (2, 4)])
s.save_and_render("rhomboid.wav", 16 * 240 / 96)
s.write(os.path.join(os.path.dirname(__file__), "demo_rhomboid.txt"))
