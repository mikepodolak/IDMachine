#!/usr/bin/env python3
"""IDMachine PULSE demo song 2, OXIDE (0.23): the new voices, patient and dark. 124 BPM, every part on the 16th grid.
A syncopated THUMP under a pentatonic PIPE line (its FM index breathing on an LFO), sparse PINs, CRISP's backbeat,
HOLLOW's off-beats into the delay, DUST and VOID in the reverb, a SINK marking each phrase. Writes
tools/demo_oxide.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=124)
s.delay(time=6, fb=50, tone=56, spread=12)          # dotted 1/8 (time 6), dark, narrow
s.reverb(size=80, decay=70, damp=84, d2r=10)
for t, snd in enumerate(["THUMP", "CRISP", "PIN", "PIPE", "HOLLOW", "DUST", "VOID", "SINK"]):
    s.sound(t, snd)
for t in range(8):
    s.ring(t, steps=16)
s.hits(0, [])

# --- A: the intro. PIPE's line, the ticks, VOID under it all
line = [(0, 0), (3, 7), (6, 3), (9, 10), (12, 5)]
s.hits(3, [st for st, _ in line])
for st, p in line:
    if p:
        s.step(3, st, pitch=p)
s.trig(3, semis=-5, level=124)
s.param(3, INDEX=24, DECAY=84)
s.lfo(3, 0, shape="TRI", rate=-2, depth=24, dest="P:INDEX")
s.fx(3, dly=30, rev=24)
s.hits(2, [2, 6, 10, 14])
s.step(2, 15, chance=40, vol=60)
s.param(2, FREQ=80)
s.lfo(2, 0, shape="S+H", rate=4, depth=14, dest="P:DECAY")
s.trig(2, level=92)
s.pan(2, pan=4)
s.hits(6, [0, 8])
s.param(6, DECAY=100)
s.fx(6, rev=36)
s.trig(6, level=110)

# --- B: the groove. THUMP's syncopation, CRISP's backbeat, HOLLOW's off-beats into the delay, a SINK every 4 bars
s.new_pattern(1)
s.hits(0, [0, 7, 10])
s.step(0, 7, vol=84)
s.trig(0, level=127)
s.hits(1, [4, 12])
s.step(1, 15, chance=36, vol=56)
s.fx(1, rev=20)
s.trig(1, level=116)
s.hits(4, [2, 11])
s.fx(4, dly=56, rev=30)
s.trig(4, semis=-2, level=108)
s.pan(4, pan=-6)
s.hits(7, [0])
s.step(7, 0, cond="1:4")
s.trig(7, level=127)

# --- C: the variation. THUMP pushes (13), PIPE's index opens, DUST over the off-beats, ticks doubled at the end
s.new_pattern(2)
s.hits(0, [0, 7, 10, 13])
s.step(0, 13, vol=76)
s.param(3, INDEX=40)
s.hits(5, [6, 14])
s.fx(5, rev=28)
s.trig(5, level=100)
s.pan(5, pan=6)
s.step(2, 14, ratchet=2)
s.step(1, 12, ratchet=2, cond="4:4")

# --- D: the break. From the groove: THUMP and CRISP out, the SINK on every bar, PIPE deep in the reverb
s.go(1)
s.new_pattern(3)
s.hits(0, [])
s.hits(1, [12])
s.step(7, 0, cond="ALWAYS")
s.fx(3, rev=56, dly=40)
s.hits(2, [2, 10])

s.verify()
s.chain([(0, 2), (1, 4), (2, 4), (3, 2), (2, 4)])
s.save_and_render("oxide.wav", 16 * 240 / 124 + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_oxide.txt"))
