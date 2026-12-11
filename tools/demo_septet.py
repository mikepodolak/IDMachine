#!/usr/bin/env python3
"""IDMachine PULSE demo song 2, SEPTET (0.26): in 7/8, about a minute and a half. Every ring 14 steps with SNAP off
(the bar seven eighths, 3+2+2; 137 BPM on the screen, the 16ths at 120). Nine patterns that keep changing it: an
intro that builds, a groove in three variations, a break, a build, a peak, an outro. Inside each, steps that play
only on some bars (1:4 .. 4:4) and slow LFOs (FILL, FM index) so no two bars are quite the same. Each track a family
of hits (step locks, parameter locks). FMCHRD's long chord tones in the reverb; the 1 never the same hit two bars running (THUMP, then SUBTIK), the
low line (SINK) around it, not on it; the song's PUNCH track washes,
crushes and throws only on the bar and the half bar, the two places the 16ths of a 4/4 bar meet the 14ths of this
one. Writes tools/demo_septet.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

BPM = 137
s = Song(bpm=BPM)
s.delay(time=10, fb=38, tone=52, spread=10)          # half a bar: 7 of its 14ths
s.reverb(size=86, decay=70, damp=86, d2r=14)
for t, snd in enumerate(["THUMP", "CRISP", "PIN", "FMCHRD", "SMEAR", "TOM", "VOID", "SINK"]):
    s.sound(t, snd)
for t in range(8):                       # (SNAP off: 14 even steps, not pulled to a 4/4 bar's 32nds)
    s.ring(t, steps=14 if t != 4 else 5)
    s.motion(t, snap=False)
s.hits(0, [])

# ---- A1 (0): the intro. FMCHRD's chord tones, a few ticks, VOID under it
s.param(3, INDEX=14, DECAY=118)
s.hits(3, [0, 8])
s.step(3, 8, pitch=-2)
s.step_param(3, 8, RATIO=2.0, INDEX=20)
s.trig(3, semis=-12, level=92)
s.fx(3, dly=20, rev=56)
s.lfo(3, 0, shape="TRI", rate=-4, depth=16, dest="P:INDEX")   # (16 bars: the chord's colour across the song)
s.hits(2, [0, 6, 10])
s.step_sound(2, 6, "DUST")
s.step(2, 10, vol=56)
s.trig(2, level=80)
s.hits(6, [0, 9])                        # (VOID: never the same place for long; long swells, short ghosts, doubles)
s.step(6, 0, cond="1:4")
s.param(6, DECAY=110)
s.step_param(6, 9, DECAY=40, INDEX=12)   # a short ghost of it
s.step(6, 9, vol=56, cond="3:4")
s.fx(6, rev=40)
s.trig(6, level=96)

# ---- A2 (1): the ticks fill in (each its own), the grains' quintuplet faint, the sub
s.new_pattern(1)
s.hits(2, [0, 2, 3, 4, 6, 8, 9, 10, 12, 13])
for st, snd in ((2, "DUST"), (4, "METTIK"), (8, "FMTIK"), (9, "BITTIK"), (12, "HATCL"), (13, "DUST")):
    s.step_sound(2, st, snd)
for st, v in ((3, 50), (10, 70), (13, 46)):
    s.step(2, st, vol=v)
s.step(2, 6, cond="NOT 1ST")
s.motion(2, chance=116)
s.lfo(2, 0, shape="TRI", rate=-3, depth=-22, dest="FILL")     # (8 bars: thinning, filling)
s.hits(4, [0, 3])
s.fx(4, rev=28)
s.trig(4, level=60)
s.hits(7, [9, 12])                       # (the low line: never on the 1, a new note on some bars)
s.step(7, 9, pitch=-2, cond="NOT 1ST")
s.step(7, 12, pitch=3, cond="4:4")
s.trig(7, level=112)

# ---- B1 (2): the groove. Kick 3+2+2, CRISP on the 2
s.new_pattern(2)
s.hits(0, [0, 6, 10])                    # (the 1: THUMP on odd bars, SUBTIK (T8's) on even; the third hit DULL)
s.step(0, 0, cond="1:2")
s.step(0, 6, vol=80)
s.step_sound(0, 10, "DULL")
s.trig(0, level=124)
s.hits(7, [0, 9, 12])
s.step_sound(7, 0, "SUBTIK")
s.step(7, 0, cond="2:2")
s.hits(6, [8, 9, 12, 13])                # VOID: on the half bar some bars, ghosts after it, a double at the end of four
s.step(6, 8, cond="2:4")
s.step(6, 12, cond="4:4")
s.step_param(6, 12, DECAY=60)
s.step_param(6, 13, DECAY=40, INDEX=20)
s.step(6, 13, vol=60, cond="4:4")
s.hits(1, [6])
s.fx(1, rev=16)
s.trig(1, level=110)
s.trig(4, level=70)
s.hits(3, [0])

# ---- B2 (3): ghosts (SWISH, CLONK) on some bars, TOM's answer every other bar, the sub's second note
s.new_pattern(3)
s.hits(1, [6, 12, 13])
s.step_sound(1, 12, "SWISH")
s.step_sound(1, 13, "CLONK")
s.step(1, 12, vol=60, cond="NOT 1ST")
s.step(1, 13, vol=50, cond="3:4")
s.hits(5, [11, 13])
s.step_sound(5, 13, "HOLLOW")
s.step(5, 11, pitch=-3, cond="2:2")
s.step(5, 13, pitch=-7, cond="2:2")
s.trig(5, level=94)
s.pan(5, pan=-4)
s.hits(7, [0, 5, 9, 12])
s.step(7, 5, pitch=-5, cond="2:4")
s.hits(6, [3, 9, 10])                    # VOID: early in the bar a fifth down every other bar, ghosts in pairs
s.step(6, 3, pitch=-5, cond="1:2")
s.step(6, 10, vol=50, cond="NOT 1ST")
s.step_param(6, 10, DECAY=36)

# ---- C1 (4): the break. Kick and CRISP out; FMCHRD more often, VOID every bar
s.new_pattern(4)
s.hits(0, [])
s.hits(1, [])
s.hits(5, [])
s.hits(3, [0, 5, 8, 12])
s.step(3, 5, pitch=3)
s.step(3, 12, pitch=-5, cond="2:2")
s.hits(6, [0, 1, 7])                     # the break: the long swell, on the 1 one bar, a fifth down just after it the next
s.step(6, 0, cond="1:2")
s.step(6, 1, pitch=-5, cond="2:2")
s.step_param(6, 1, DECAY=110)
s.step_sound(6, 7, "SMEAR")
s.step(6, 7, vol=70, cond="3:4")
s.hits(2, [0, 4, 8, 12])
s.hits(7, [8])
s.step(7, 8, pitch=-7, cond="1:2")

# ---- C2 (5): the build. The kick returns on 1 only, ticks ratchet on the last bar of four, TOM rolls in
s.new_pattern(5)
s.hits(0, [0])
s.hits(2, [0, 2, 3, 4, 6, 8, 9, 10, 12, 13])
s.step(2, 13, ratchet=3, cond="4:4")
s.hits(5, [10, 11, 12, 13])
for st, p in ((10, 0), (11, -2), (12, -5), (13, -7)):
    s.step(5, st, pitch=p if p else None, cond="4:4")
s.hits(3, [0, 8])
s.hits(7, [8, 12])
s.step(7, 12, pitch=-2)
s.hits(6, [6, 12])                       # VOID rolling into the turned groove
s.step(6, 12, ratchet=3, cond="4:4")
s.step_param(6, 6, DECAY=50)

# ---- B3 (6): the groove turned over: kick 2+2+3 (0, 4, 8), DULL in the middle, CRISP on 8, the grains louder
s.go(3)
s.new_pattern(6)
s.hits(0, [0, 4, 8])
s.step_sound(0, 4, "THWACK")
s.step(0, 8, cond="NOT 1ST")
s.hits(1, [8, 12, 13])
s.trig(4, level=84)
s.hits(4, [0, 2, 3])
s.step_sound(4, 3, "FIZZ")
s.step_param(2, 0, DECAY=40)
s.hits(6, [6, 11, 13])                   # VOID: late, ghosts, a RISER at the end of four
s.step(6, 6, cond="3:4")
s.step_sound(6, 11, "RISER")
s.step(6, 11, cond="4:4", vol=70)

# ---- B4 (7): the peak. The 3+2+2 kick back with an extra hit on bars 2 and 4, CRISP's roll on bar 4, all in
s.new_pattern(7)
s.hits(0, [0, 6, 10, 12])
s.step_sound(0, 10, "DULL")
s.step(0, 12, cond="2:2", vol=70)
s.hits(1, [6, 12, 13])
s.step(1, 6, ratchet=2, cond="4:4")
s.hits(3, [0, 8])
s.hits(5, [11, 13])
s.hits(6, [2, 8, 9])                     # VOID: a double on the half bar, a fifth down early in the bar on bar 3
s.step(6, 2, pitch=-5, cond="3:4")
s.step(6, 9, vol=64)

# ---- OUT (8): the outro. Back to the intro's ticks and chords, the sub's last notes
s.go(1)
s.new_pattern(8)
s.hits(4, [])
s.hits(7, [9])
s.hits(6, [0])                           # the outro: VOID back on the 1, every other bar
s.step(6, 0, cond="1:2")

s.verify()
CHAIN = [(0, 4), (1, 4), (2, 8), (3, 8), (4, 4), (5, 4), (6, 8), (7, 8), (8, 4)]   # 52 bars
s.chain(CHAIN)
BARS = sum(r for _, r in CHAIN)
# the song's PUNCH track (bar, 16th, PUNCH, 16ths held), only on 0 and 8 (where the 16ths meet the 14ths):
# CRUSH 8, THROW 9, WASH 10
s.punch_song([
    (7, 8, 10, 8),                       # the intro washed into the groove
    (15, 8, 9, 1),                       # a throw
    (19, 0, 8, 8),                       # a crushed bar
    (23, 8, 10, 8),                      # washed into the break
    (24, 0, 10, 16), (27, 0, 10, 16),    # the break: its first and last bars washed
    (31, 8, 8, 8),                       # crushed into the turned groove
    (35, 8, 9, 1), (39, 8, 9, 1),        # throws
    (39, 0, 10, 8),                      # a swell into the peak
    (43, 0, 8, 8), (47, 8, 10, 8),       # the peak: a crush, a swell
    (48, 0, 10, 16), (51, 0, 10, 16),    # the outro washed
], bars=BARS)
s.save_and_render("septet.wav", BARS * 240 / BPM + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_septet.txt"))
