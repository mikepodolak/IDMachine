#!/usr/bin/env python3
"""IDMachine PULSE demo song 2, SEPTET (0.26): in 7/8. Every ring 14 steps, so the bar is seven eighths (3+2+2); 137
BPM on the screen, the 16ths (14 a bar) at 120. Each track a family of hits, not one sound: its steps their own sounds (step
locks) or their own FM index, ratio, decay (parameter locks), so nothing repeats exactly. A quintuplet of grains
floats over it (5 steps against the 14). The song's PUNCH track filters, crushes and throws it, never a repeat (the
repeats count in 16ths of the bar; this bar is in 14ths). Writes tools/demo_septet.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

s = Song(bpm=137)
s.delay(time=10, fb=40, tone=56, spread=12)    # half a bar: 7 of its 14ths, on the grid
s.reverb(size=84, decay=66, damp=86, d2r=12)
for t, snd in enumerate(["THUMP", "CRISP", "PIN", "PIPE", "SMEAR", "TOM", "VOID", "ABYSS"]):
    s.sound(t, snd)
for t in range(8):                       # (SNAP off: 14 even steps, not pulled to a 4/4 bar's 32nds)
    s.ring(t, steps=14 if t != 4 else 5)
    s.motion(t, snap=False)
s.hits(0, [])

# --- A: the intro. The ticks (a different tick on every step), the bodies' line, the sub
s.hits(2, [0, 2, 3, 4, 6, 8, 9, 10, 12, 13])
for st, snd in ((2, "DUST"), (4, "METTIK"), (8, "FMTIK"), (9, "BITTIK"), (12, "HATCL"), (13, "DUST")):
    s.step_sound(2, st, snd)
for st, v in ((3, 50), (10, 70), (13, 46)):
    s.step(2, st, vol=v)
s.motion(2, chance=116)
s.trig(2, level=84)
s.param(3, INDEX=20, DECAY=74)
s.hits(3, [0, 3, 5, 8, 11])
s.step_param(3, 3, RATIO=2.76, INDEX=34)
s.step_param(3, 5, RATIO=1.5, DECAY=56)
s.step_sound(3, 8, "TINE")
s.step_sound(3, 11, "BLOCK")
for st, p in ((0, 0), (3, 7), (5, 3), (8, 10), (11, 5)):
    if p:
        s.step(3, st, pitch=p)
s.trig(3, semis=-5, level=110)
s.fx(3, dly=26, rev=18)
s.hits(7, [0, 9])
s.step(7, 9, pitch=-2, cond="2:2")
s.trig(7, level=127)

# --- B: the groove. Kick 3+2+2 (its third hit SUBTIK), CRISP on the 2, EDGE and CLONK as ghosts, TOM's answer
s.new_pattern(1)
s.hits(0, [0, 6, 10])
s.step_sound(0, 10, "SUBTIK")
s.step(0, 6, vol=80)
s.trig(0, level=124)
s.hits(1, [6, 12, 13])
s.step_sound(1, 12, "EDGE")
s.step_sound(1, 13, "CLONK")
s.step(1, 12, vol=60, chance=90)
s.step(1, 13, vol=50, chance=56)
s.trig(1, level=112)
s.fx(1, rev=16)
s.hits(5, [11, 13])
s.step_sound(5, 13, "HOLLOW")
s.step(5, 11, pitch=-3, cond="2:2")
s.step(5, 13, pitch=-7, cond="2:2")
s.trig(5, level=96)
s.pan(5, pan=-4)

# --- C: the variation. The quintuplet of grains, the kick's middle hit DULL, the ticks thinning on an LFO
s.new_pattern(2)
s.hits(4, [0, 2, 3])
s.step_sound(4, 3, "FIZZ")
s.fx(4, rev=28)
s.trig(4, level=80)
s.pan(4, pan=4)
s.step_sound(0, 6, "DULL")
s.lfo(2, 0, shape="TRI", rate=-1, depth=-30, dest="FILL")
s.step_param(3, 0, INDEX=40, DECAY=90)
s.step(1, 6, ratchet=2, cond="4:4")

# --- D: the break. From the groove: kick and CRISP out; VOID under it; the line into the reverb
s.go(1)
s.new_pattern(3)
s.hits(0, [])
s.hits(1, [12])
s.hits(6, [0])
s.param(6, DECAY=110)
s.fx(6, rev=44)
s.trig(6, level=104)
s.fx(3, rev=60, dly=44)

s.verify()
CHAIN = [(0, 2), (1, 4), (2, 4), (3, 2), (2, 4)]
s.chain(CHAIN)
# the song's PUNCH track (bar, 16th of the bar, PUNCH 1..16, 16ths held): LP 6, HP 7, CRUSH 8, THROW 9, WASH 10
s.punch_song([
    (1, 12, 9, 2),                       # a throw into bar 2's turn
    (5, 8, 6, 8),                        # the low-pass through the groove's last half bar
    (6, 4, 8, 3), (6, 12, 8, 2),         # crushes into the variation
    (9, 0, 9, 2), (9, 8, 9, 2),          # throws on the variation's off-beats
    (10, 0, 10, 16),                     # the break: washed
    (11, 0, 7, 12), (11, 8, 10, 8),      # its second bar high-passed, washed again
    (15, 8, 6, 8), (15, 12, 8, 4),       # the end: low-pass and crush together
], bars=16)
s.save_and_render("septet.wav", 16 * 240 / 137 + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_septet.txt"))
