#!/usr/bin/env python3
"""The sizzle reel's run: ORRERY built and saved (tools/demo_orrery.py), then played in song mode while the
instrument is driven through each feature. Pages are changed while a card hides the screen (the composer draws the
cards over those bars); in a demo only the feature's own moves happen. A shot every 33 ms, kept in step with the
simulated clock. Writes the host script to stdout."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))
from demo_orrery import build, starts, BPM

s = build()
BAR = 240000.0 / BPM
SEG, NBARS = starts()
B = {(k, kind): b for k, kind, b in SEG}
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


def card(k):
    return B[(k, "card")]


def demo(k):
    return B[(k, "demo")]


# tracks: ORBITS, as it is. speeds: ORBITS a bar, then T5's MOTION (3 turns in 4 bars)
at(demo("speeds") + 1, 0, *go(4, "SEQ", 1))
# engines: T5's EDIT page, the pattern (and its sound) changing under it each bar
at(card("engines"), 8, *go(4, "EDIT", 0))
# shape: T6's FILTER, closed over a bar, opened over the next
at(card("shape"), 8, *go(5, "ENV", 1))
d = demo("shape")
for i in range(14):
    at(d, 1 + i, "spin K2 -4")
    at(d + 1, 1 + i, "spin K2 4")
# LFOs: LFO 1, LFO 2, then EDIT, a bar each
at(card("lfos"), 8, *go(4, "LFO", 0))
d = demo("lfos")
at(d + 1, 0, *go(4, "LFO", 1))
at(d + 2, 0, *go(4, "EDIT", 0))
# presets: SEL + PRESET on T5 every two beats, from before its first hit
d = demo("presets")
at(d, 0.5, "press SEL")
for (b, x), n in zip(((d, 1), (d, 9), (d + 1, 1), (d + 1, 9)), (1, 1, 3, 3)):   # zaps, pings, tones, bodies
    at(b, x, f"spin PRESET {n}")
at(d + 1, 15, "release SEL")
# GEN on T5: the page found under the card, then set up as the demo starts; locked a bar, opened over the next
at(card("gen"), 8, *cmds(lambda: s.sel(4)), "tap ARP")
s.ctx = "GEN"
d = demo("gen")
at(d, 0.3, "spin K3 1", "spin K3 1", "spin K3 1", "spin K1 70", "spin K4 45")
for i in range(8):
    at(d + 1, 1 + i * 2, "spin K1 -4")
# CHOP: keys held on the GEN page
d = demo("chop")
at(d, 0, *keyhold(4, int(BAR / 2)))
at(d, 8, "key w8 down 100", "key w11 down 100")
at(d, 15, "key w11 up", "key w8 up")
at(d + 1, 0, "key w0 down 100", "key w3 down 100")
at(d + 1, 7, "key w3 up", "key w0 up")
at(d + 1, 8, *keyhold(12, int(BAR / 3)))
# PUNCH over FULL, four bars
at(card("punch"), 8, *go(4, "FX", 3))
d = demo("punch")
P = [(0, 4, 1, 4), (0, 12, 2, 2), (0, 14, 3, 2),          # (bar, 16th, PUNCH key 0-based, 16ths held)
     (1, 4, 4, 4), (1, 10, 10, 6),
     (2, 0, 7, 4), (2, 8, 12, 4), (2, 12, 13, 4),
     (3, 0, 0, 4), (3, 6, 2, 2), (3, 8, 15, 8)]
for b, x, k, n in P:
    at(d + b, x, *keyhold(k, int(BAR / 16 * n) - 10))
# songs: the SONG page
at(card("songs"), 8, *go(0, "HOME", 4))
# mixer: a bar each: T2 muted, T1's level down and up, T4 soloed
at(card("mixer"), 8, *go(0, "HOME", 2))
d = demo("mixer")
at(d, 0.3, "key w1 down 100", "wait 30", "key w1 up")
at(d + 1, 0, "key w1 down 100", "wait 30", "key w1 up")
for i in range(6):
    at(d + 1, 0.5 + i, "spin K1 -6")
    at(d + 1, 8.5 + i, "spin K1 6")
at(d + 2, 0.3, "press SEL", "key w3 down 100", "wait 30", "key w3 up", "release SEL")
at(d + 2, 15.5, "press SEL", "key w3 down 100", "wait 30", "key w3 up", "release SEL")
END = NBARS * BAR


def cost(c):
    """simulated ms a command takes (base/host/plat_host.c)"""
    w = c.split()
    return {"wait": lambda: int(w[1]), "tap": lambda: 80, "press": lambda: 2, "release": lambda: 2,
            "key": lambda: 2, "tapkey": lambda: 90, "spin": lambda: 1}.get(w[0], lambda: 0)()


ev.sort(key=lambda e: e[0])
L = s.L + ["wav sizzle.wav", "tap PLAY"]   # (frame k at 80 + 33 k ms after the wav starts)
t = 0.0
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
    w = max(1, int(round(f * 33 - t)))
    L.append(f"wait {w}")
    t += w
L += ["tap PLAY", "wait 3000", "wavstop"]
print("\n".join(L))
