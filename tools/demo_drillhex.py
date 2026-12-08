#!/usr/bin/env python3
"""IDMachine PULSE demo song 3, DRILLHEX: drill'n'bass in the spirit of late-90s Aphex Twin and Squarepusher.
172 BPM. A melancholy KEYS arpeggio at half speed over the whole thing (minor, with the 9th); broken kicks, snares
with ratchet rolls, 32nd hats; a second snare at double speed whose hit count an S+H scrambles; crushed stutters
thrown about the stereo field; an acid bass, its filter an S+H. Writes tools/demo_drillhex.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=172)
s.delay(time=5, fb=56, tone=70, spread=120)          # 1/8, ping-pong
s.reverb(size=100, decay=80, damp=56, d2r=24)
for t, snd in enumerate(["SUB808", "SNAP", "RIM", "SHAKER", "KEYS", "HAT CL", "STUTTR", "BLOOP"]):
    s.sound(t, snd)

# --- A1: the intro. The arpeggio (16 steps at 1/2: a phrase every two bars), hats sparse
s.hits(0, [])
s.ring(4, steps=16)
s.motion(4, speed="1/2")
arp = [(0, 0), (2, 7), (4, 10), (6, 14), (8, 3), (10, 7), (12, 10), (14, 15)]
s.hits(4, [st for st, _ in arp])
for st, p in arp:
    if p:
        s.step(4, st, pitch=p)
s.step(4, 15, pitch=12, chance=50, vol=70)
s.fx(4, dly=40, rev=70)
s.lfo(4, 0, shape="TRI", rate=-2, depth=20, dest="K1")
s.trig(4, level=127)
s.hits(5, [2, 6, 10, 14])
s.motion(5, chance=110)
s.fx(5, dly=16)
s.pan(5, pan=16)
s.trig(5, level=66)

# --- A2: the breaks. Kick on 1 and the and of 3, snare's backbeat, ghosts and a roll; 32nd hats; shaker; acid bass
s.new_pattern(1)
s.hits(0, [0, 10])
s.step(0, 3, chance=44)
s.hits(1, [4, 12])
s.step(1, 7, vol=50)
s.step(1, 15, vol=70, ratchet=2)
s.fx(1, rev=26)
s.trig(1, level=104)
s.motion(5, speed="2")
s.hits(5, [0, 2, 4, 6, 8, 10, 12, 14])
s.step(5, 14, ratchet=3)
s.ring(5, warp=72)
s.motion(5, chance=96)
s.ring(3, steps=12)
s.hits(3, [1, 4, 7, 10])
s.motion(3, speed="4/3")
s.pan(3, pan=-24)
s.trig(3, level=64)
s.trig(7, semis=-12)
s.ring(7, steps=16)
s.hits(7, [0, 3, 6, 10, 13])
s.step(7, 3, pitch=12)
s.step(7, 10, pitch=-2)
s.step(7, 13, pitch=3)
s.filt(7, kind="LP", cut=50, res=72, drive=40)
s.lfo(7, 0, shape="S+H", rate=4, depth=40, dest="CUT")
s.trig(7, level=76)
s.trig(0, level=88)

# --- A3: the drill. A second snare at double speed, its hits scrambled; stutters; extra kicks; the snare's fills
s.new_pattern(2)
s.ring(2, steps=16)
s.motion(2, speed="2")
s.hits(2, [1, 5, 6, 9, 13, 14])
s.step(2, 6, ratchet=4)
s.step(2, 13, ratchet=3)
s.motion(2, chance=80)
s.lfo(2, 0, shape="S+H", rate=2, depth=40, dest="FILL")
s.fx(2, dly=24, bits=30)
s.pan(2, pan=18)
s.trig(2, level=82)
s.ring(6, steps=7)
s.motion(6, speed="3", chance=56)
s.hits(6, [0, 3])
s.fx(6, bits=60, dly=40)
s.lfo(6, 0, shape="S+H", rate=4, depth=60, dest="PAN")
s.trig(6, level=70)
s.hits(0, [0, 7, 10, 13])
s.step(0, 3, chance=44)
s.step(1, 10, vol=60, ratchet=4, cond="1:2")
s.lfo(5, 0, shape="TRI", rate=1, depth=30, dest="WARP")

# --- A4: the break. The intro with the bass, a half-time snare in the reverb
s.go(0)
s.new_pattern(3)
s.trig(7, semis=-12)
s.ring(7, steps=16)
s.hits(7, [0, 6, 10])
s.filt(7, kind="LP", cut=40, res=60)
s.hits(1, [8])
s.fx(1, rev=96)
s.trig(1, level=96)

s.verify()
s.chain([(0, 2), (1, 4), (2, 4), (3, 4), (1, 4), (2, 4)])
s.save_and_render("drillhex.wav", 22 * 240 / 172)
s.write(os.path.join(os.path.dirname(__file__), "demo_drillhex.txt"))
