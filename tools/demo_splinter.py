#!/usr/bin/env python3
"""IDMachine PULSE demo song 3, SPLINTER (0.26): aggressive, 168 BPM, 4/4, about seventy seconds. Broken kicks that
change hit by hit (THWACK, SUBTIK, DULL), CRISP's backbeat with EDGE rims and rolls, 32nd ticks (speed 2), a juggled
percussion track (FMPERC, CLONK, HOLLOW, CRACK, TOM, FMMETL, NZGRIT, each step its own), RUBBER's low riff, GRIME's driven noise, METTIK's 12
against the bar, SINK drops on some bars only. Eight patterns; steps on 1:4 .. 4:4, S+H and slow LFOs. The song's
PUNCH track juggles it from the first bars: 1/8 to 1/64 repeats, stops, reverses, octaves, rolls,
crushes, on nearly every bar. Writes
tools/demo_splinter.txt."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_lib import Song

BPM = 168
s = Song(bpm=BPM)
s.delay(time=5, fb=34, tone=60, spread=10)           # 1/8
s.reverb(size=60, decay=48, damp=80, d2r=6)
for t, snd in enumerate(["THWACK", "CRISP", "PIN", "FMPERC", "RUBBER", "GRIME", "METTIK", "SINK"]):
    s.sound(t, snd)
for t in range(8):
    s.ring(t, steps=16)
s.hits(0, [])

# ---- A (0): the intro. 32nd ticks, the glitch track, RUBBER's riff
s.motion(2, speed="2", chance=104)
s.hits(2, [0, 2, 3, 4, 6, 8, 10, 11, 12, 14])
for st, snd in ((3, "DUST"), (6, "BITTIK"), (11, "HATCL"), (14, "DUST")):
    s.step_sound(2, st, snd)
for st, v in ((2, 56), (10, 60), (12, 50)):
    s.step(2, st, vol=v)
s.lfo(2, 0, shape="S+H", rate=4, depth=18, dest="P:DECAY")
s.trig(2, level=68)
s.hits(3, [5, 9, 13])                    # (a percussion track juggled: every hit another body)
s.step_sound(3, 9, "CLONK")
s.step_sound(3, 13, "HOLLOW")
s.step(3, 13, cond="2:2", pitch=-5)
s.trig(3, level=88)
s.hits(4, [0, 3, 6, 11, 14])
for st, p in ((3, 0), (6, 3), (11, -2), (14, 5)):
    if p:
        s.step(4, st, pitch=p)
s.step(4, 14, cond="2:2")
s.step_param(4, 6, INDEX=60)
s.trig(4, semis=-12, level=106)
s.lfo(4, 0, shape="TRI", rate=-3, depth=14, dest="P:INDEX")

# ---- B1 (1): the breakbeat. Kick 0, 3 (some bars), 10; CRISP 4, 12; EDGE rims; GRIME's off-beats
s.new_pattern(1)
s.hits(0, [0, 3, 10, 13])
s.step(0, 3, cond="NOT 1ST")
s.step_sound(0, 10, "SUBTIK")
s.step_sound(0, 13, "DULL")
s.step(0, 13, cond="2:2")
s.trig(0, level=124)
s.hits(1, [4, 7, 12, 14])
s.step_sound(1, 7, "EDGE")
s.step_sound(1, 14, "EDGE")
s.step(1, 7, vol=58)
s.step(1, 14, vol=52, cond="3:4")
s.trig(1, level=114)
s.hits(5, [2, 6, 10])
s.step(5, 10, cond="2:2")
s.trig(5, level=72)
s.hits(7, [0])
s.step(7, 0, cond="1:4")
s.trig(7, level=118)

# ---- B2 (2): busier. The kick doubled on bar 4, CRISP's roll at the end of four, the glitch track crushed harder
s.new_pattern(2)
s.hits(0, [0, 3, 6, 10, 13])
s.step(0, 6, cond="4:4", vol=80)
s.hits(1, [4, 7, 12, 14, 15])
s.step(1, 15, ratchet=4, cond="4:4")
s.hits(3, [1, 5, 9, 11, 13])
s.step_sound(3, 1, "CRACK")
s.step(3, 1, cond="3:4")
s.step_sound(3, 11, "TOM")
s.step(3, 11, pitch=-7)
s.fx(3, bits=24)
s.step_param(2, 0, DECAY=20)

# ---- C (3): the break, half time. Kick on 1, CRISP on 3, RUBBER held long, METTIK's 12 against it
s.new_pattern(3)
s.hits(0, [0])
s.hits(1, [8])
s.hits(5, [])
s.param(4, DECAY=90)
s.hits(4, [0, 6])
s.ring(6, steps=12)
s.motion(6, speed="4/3")
s.hits(6, [0, 5, 8])
s.trig(6, level=76)
s.hits(2, [0, 4, 8, 12])
s.hits(3, [6, 14])
s.step_sound(3, 6, "FMMETL")
s.step_sound(3, 14, "NZGRIT")
s.step(3, 14, cond="2:2")

# ---- D (4): the build. Ticks every 32nd ratcheting on bar 4, the kick on every quarter, rolls everywhere
s.new_pattern(4)
s.hits(0, [0, 4, 8, 12])
s.step_sound(0, 4, "SUBTIK")
s.step_sound(0, 12, "DULL")
s.hits(1, [12, 13, 14, 15])
s.step(1, 14, ratchet=2, cond="4:4")
s.step(1, 15, ratchet=4)
s.hits(2, list(range(16)))
s.step(2, 15, ratchet=3, cond="4:4")
s.param(4, DECAY=60)
s.hits(4, [0, 3, 6, 11, 14])

# ---- B3 (5): the peak. B2's beat, METTIK's 12 over it, the SINK drop every other bar, the riff up a fourth
s.go(2)
s.new_pattern(5)
s.ring(6, steps=12)
s.motion(6, speed="4/3")
s.hits(6, [0, 5, 8])
s.trig(6, level=72)
s.step(7, 0, cond="1:2")
s.trig(4, semis=-7)

# ---- OUT (6): the outro. The ticks and the glitch track; the riff alone, then nothing
s.go(0)
s.new_pattern(6)
s.hits(4, [0, 6])
s.param(4, DECAY=100)

s.verify()
CHAIN = [(0, 4), (1, 8), (2, 8), (3, 4), (4, 4), (5, 8), (2, 8), (6, 4)]   # 48 bars
s.chain(CHAIN)
BARS = sum(r for _, r in CHAIN)
# the song's PUNCH track (bar, 16th, PUNCH, 16ths): 1/16 2, 1/32 3, 1/64 4, STOP 5, CRUSH 8, REVRS 11, GATE 12,
# OCT DN 13, OCT UP 14, ROLL 16
P = []                                   # (from the first bars: the beat stuttered, reversed, bounced, juggled)
for b in range(BARS):
    k = b % 4
    if b < 4:                            # the intro: flicks already
        P += [(b, 12, 3, 2)] if k == 1 else [(b, 14, 2, 2)] if k == 3 else []
        continue
    if 27 <= b < 31:                     # the break: room, a reverse out of it
        P += [(b, 8, 11, 8)] if b == 30 else []
        continue
    if k == 0:
        P += [(b, 6, 2, 2)]              # a 1/16 bounce after the 1
    elif k == 1:
        P += [(b, 4, 1, 2), (b, 12, 3, 2)]   # 1/8 juggled on the backbeat, a 1/32 flick
    elif k == 2:
        P += [(b, 8, 11, 4)] if b % 8 == 2 else [(b, 10, 2, 2), (b, 14, 4, 2)]   # reversed; or 1/16 to 1/64
    else:
        P += [(b, 12, 16, 4)] if b % 8 == 3 else [(b, 8, 3, 4), (b, 12, 4, 2), (b, 14, 5, 2)]   # a roll; or stutter, stop
P += [(16, 0, 8, 2), (36, 0, 8, 2), (12, 0, 14, 2), (21, 0, 13, 2), (39, 0, 14, 2), (43, 0, 13, 2)]
s.punch_song(sorted(P), bars=BARS)
s.save_and_render("splinter.wav", BARS * 240 / BPM + 0.5)
s.write(os.path.join(os.path.dirname(__file__), "demo_splinter.txt"))
