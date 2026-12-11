#!/usr/bin/env python3
"""IDMachine PULSE demo song 3, HELIX (0.26): 4/4 at 124 BPM, dark and heavy (half time), the parts on the 16th grid but their cycles not the
bar's: the ticks a ring of 12 sixteenths (3/4 of a bar, speed 4/3) and the bodies' line 12 eighths (a bar and a half,
speed 2/3), so the bar comes round to a new alignment each time and only meets itself every three bars. Each track
a family of hits (step locks: its steps their own sounds; parameter locks: their own index, ratio, decay); the
ticks' FILL breathing on a slow LFO. The song's PUNCH track plays repeats, a stop, a reverse, washes and a roll over
it. Writes tools/demo_helix.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=124)
s.delay(time=8, fb=40, tone=48, spread=8)            # a quarter: on the beat, dark
s.reverb(size=86, decay=70, damp=96, d2r=14)
for t, snd in enumerate(["THUMP", "CRISP", "PIN", "HOLLOW", "FIZZ", "FMTIK", "VOID", "ABYSS"]):
    s.sound(t, snd)
for t in (0, 1, 4, 5, 6, 7):
    s.ring(t, steps=16)
s.hits(0, [])

# --- A: the intro. The ticks' 12 (every tick its own), the bodies' 12 eighths, the sub
s.ring(2, steps=12)
s.motion(2, speed="4/3", chance=118)
s.hits(2, [0, 3, 5, 6, 9, 11])
for st, snd in ((3, "DUST"), (6, "METTIK"), (9, "DUST")):
    s.step_sound(2, st, snd)
for st, v in ((5, 52), (11, 44)):
    s.step(2, st, vol=v)
s.param(2, FREQ=70)                      # (PIN darker: its band lower)
s.trig(2, level=74)
s.ring(3, steps=12)
s.motion(3, speed="2/3")
s.hits(3, [0, 5, 9])
s.param(3, DECAY=96, INDEX=10)
s.step_param(3, 5, RATIO=2.5, DECAY=110)
s.step_param(3, 9, INDEX=18)
for st, p in ((5, -5), (9, -2)):
    s.step(3, st, pitch=p)
s.trig(3, semis=-12, level=104)
s.fx(3, dly=18, rev=40)
s.hits(7, [0, 11])
s.step(7, 11, pitch=-5, cond="2:2")
s.trig(7, level=127)

# --- B: the groove. PULSE's kick with DULL and SINK among it, EDGE's backbeat with CRISP and CLONK, SWISH off-beats
s.new_pattern(1)
s.hits(0, [0, 10])                       # half time: heavy, not bouncing
s.step_sound(0, 10, "SUBTIK")
s.trig(0, level=124)
s.hits(1, [8, 15])
s.step_sound(1, 15, "CLONK")
s.step(1, 15, vol=48, chance=60)
s.fx(1, rev=30)
s.trig(1, level=108)
s.hits(4, [12])
s.fx(4, rev=36)
s.trig(4, level=64)
s.hits(6, [0])
s.step(6, 0, cond="1:2")
s.param(6, DECAY=110)
s.fx(6, rev=40)
s.trig(6, level=96)
s.lfo(2, 0, shape="TRI", rate=-3, depth=-26, dest="FILL")

# --- C: the variation. FMTIK's 6 eighths over it all (speed 4/3, a third ring), the kick denser, the line opening
s.new_pattern(2)
s.ring(5, steps=6)
s.motion(5, speed="4/3")
s.hits(5, [0, 2, 3, 5])
s.step_sound(5, 3, "METTIK")
s.step_param(5, 5, RATIO=11.0)
s.trig(5, level=78)
s.pan(5, pan=4)
s.hits(0, [0, 7, 10])
s.step_sound(0, 7, "SINK")
s.step(0, 7, cond="2:2")
s.step_param(3, 0, INDEX=24)

# --- D: the break. From the groove: kick and rims out; RISER into the return; the line into the reverb
s.go(1)
s.new_pattern(3)
s.hits(0, [])
s.hits(1, [8])
s.step(6, 0, cond="ALWAYS")
s.fx(3, rev=60, dly=34)

s.verify()
s.chain([(0, 2), (1, 4), (2, 4), (3, 2), (2, 4)])
# the song's PUNCH track (bar, 16th, PUNCH, 16ths): 1/8 1, 1/16 2, 1/32 3, STOP 5, LP 6, HP 7, THROW 9, REVRS 11,
# ROLL 16
s.punch_song([
    (1, 12, 2, 4),                       # a 1/16 repeat into the groove
    (3, 14, 3, 2),                       # a 1/32 flick
    (5, 12, 1, 2), (5, 14, 2, 2),        # 1/8 then 1/16 into the groove's third bar
    (5, 8, 9, 1),                        # a throw on its backbeat
    (6, 0, 8, 2),                        # the variation in on a crush
    (8, 12, 16, 4),                      # a roll
    (9, 12, 11, 4),                      # reversed into the break
    (10, 8, 10, 8), (11, 0, 10, 12),     # the break washed
    (12, 0, 9, 1),                       # a throw on the return
    (13, 12, 2, 2), (13, 14, 3, 2),      # 1/16, 1/32
    (15, 8, 10, 6), (15, 14, 5, 2),      # the end: washed, stopped
], bars=16)
s.save_and_render("helix.wav", 16 * 240 / 124 + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_helix.txt"))
