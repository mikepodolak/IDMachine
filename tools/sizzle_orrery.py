#!/usr/bin/env python3
"""The sizzle reel's run: ORRERY built and saved (tools/demo_orrery.py), then played in song mode while the
instrument is driven through the feature each chain entry was written for, a shot every 33 ms. Writes the host
script to stdout. Bars: 0 title (INTRO), 2 eight tracks (FULL), 4 speeds, 6 engines, 8 shape, 10 LFOs (3 bars),
13 presets, 15 GEN, 17 CHOP, 19 PUNCH, 21 songs (BREAK, BUILD, FULL), 24 mixer, 26 user sounds, 28 MIDI, 30 end."""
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


# 0-3: ORBITS; the INTRO, then all eight (the chain does it)
# 4-5 SPEEDS: MOTION on T1 (1), T3 (3/2), T5 (3/4), T7 (1/2), half a bar each
s.pat = 2
at(4, 0, *go(0, "SEQ", 1))
at(4, 8, *go(2, "SEQ", 1))
at(5, 0, *go(4, "SEQ", 1))
at(5, 8, *go(6, "SEQ", 1))
# 6-7 ENGINES: EDIT on the one playing: T5 classic, T6 FM DRUM, T7 NOISE2, then all three on ORBITS
s.pat = 3
at(6, 0, *go(4, "EDIT", 0))
at(6, 8, *go(5, "EDIT", 0))
at(7, 0, *go(6, "EDIT", 0))
at(7, 8, *go(6, "HOME", 0))
# 8-9 SHAPE: T6's low-pass closed over a bar and opened again
s.pat = 4
at(8, 0, *go(5, "ENV", 1))
for i in range(14):
    at(8, 2 + i, "spin K2 -4")
for i in range(14):
    at(9, 2 + i, "spin K2 4")
# 10-12 LFOS: T5's LFO 1, LFO 2, then EDIT, where TONE and MATTER move as they play
s.pat = 5
at(10, 0, *go(4, "LFO", 0))
at(10, 12, *go(4, "LFO", 1))
at(11, 8, *go(4, "EDIT", 0))
# 13-14 PRESETS: SEL + PRESET on T5, a family a beat (EDIT stays under it)
s.pat = 6
at(13, 0, "press SEL")
for b in (13, 14):
    for x in (1, 5, 9, 13):
        at(b, x, "spin PRESET 1")
at(14, 15, "release SEL")
# 15-16 GEN on T5: PITCH, locked; then LOCK opened a little at a time. 17-18 CHOP from its keys
s.pat = 7
at(15, 0, *cmds(lambda: s.sel(4)), "tap ARP", "wait 10", "spin K3 1", "spin K3 1", "spin K3 1", "spin K1 70",
   "spin K4 45")
s.ctx = "GEN"
for i in range(8):
    at(16, 1 + i * 2, "spin K1 -4")
at(17, 0, *keyhold(4, int(BAR / 2)))
at(17, 8, "key w8 down 100", "key w11 down 100")
at(17, 15, "key w11 up", "key w8 up")
at(18, 0, "key w0 down 100", "key w3 down 100")
at(18, 7, "key w3 up", "key w0 up")
at(18, 8, *keyhold(12, int(BAR / 3)))
# 19-20 PUNCH, over FULL
s.pat = 0
at(19, 0, *go(4, "FX", 3))
at(19, 4, *keyhold(1, int(BAR / 4)))
at(19, 12, *keyhold(10, int(BAR / 4)))
at(20, 4, *keyhold(4, int(BAR / 8)))
at(20, 10, *keyhold(15, int(BAR / 3)))
# 21-23 SONG: BREAK, BUILD, FULL go by
at(21, 0, *go(0, "HOME", 4))
# 24-25 MIXER: T2 muted and back, T1's level down and up, T4 soloed and back
at(24, 0, *go(0, "HOME", 2))
at(24, 4, "key w1 down 100", "wait 40", "key w1 up")
at(24, 12, "key w1 down 100", "wait 40", "key w1 up")
for i in range(4):
    at(25, i, "spin K1 -8")
for i in range(4):
    at(25, 4 + i, "spin K1 8")
at(25, 8, "press SEL", "key w3 down 100", "wait 40", "key w3 up", "release SEL")
at(25, 14, "press SEL", "key w3 down 100", "wait 40", "key w3 up", "release SEL")
# 26-27 user sounds: T1's kept, the USER page. 28-29 MIDI
at(26, 0, "press SEL", "tap SAVE", "release SEL", "tap GLO", "wait 10", *["spin SELECT 1"] * 5, "wait 5", "expect page 5")
at(28, 0, *["spin SELECT -1"] * 4, "wait 5", "expect page 1")
s.ctx = "GLO"
# 30-32 ORBITS, the end card
at(30, 0, *go(0, "HOME", 0), "wait 5", "expect page 0")
END = 32.8 * BAR
ev.sort(key=lambda e: e[0])
def cost(c):
    """simulated ms a command takes (base/host/plat_host.c)"""
    w = c.split()
    return {"wait": lambda: int(w[1]), "tap": lambda: 80, "press": lambda: 2, "release": lambda: 2,
            "key": lambda: 2, "tapkey": lambda: 90, "spin": lambda: 1}.get(w[0], lambda: 0)()


L = s.L + ["wav sizzle.wav", "tap PLAY"]   # (frame k at 80 + 33 k ms after the wav starts)
t = 0.0                                  # (simulated ms since the first frame)
f = 0
ei = 0
while t < END:
    while ei < len(ev) and ev[ei][0] <= t:
        for c in ev[ei][1]:
            L.append(c)
            t += cost(c)
        ei += 1
    L.append(f"shot f{f:05d}.png")
    f += 1
    nxt = f * 33
    L.append(f"wait {max(1, int(round(nxt - t)))}")
    t += max(1, int(round(nxt - t)))
L += ["tap PLAY", "wait 3000", "wavstop"]
print("\n".join(L))
