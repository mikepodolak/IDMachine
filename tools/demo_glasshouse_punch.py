#!/usr/bin/env python3
"""IDMachine PULSE: GLASSHOUSE, longer and with its PUNCH track (0.27). The song as built (tools/demo_song.py) is
loaded on a first start (run it on 0.26.0, whose GLASSHOUSE is the 17-bar original); four variations of its patterns are made beside them (A2b, A3b, A4b, A1b: a few hits
moved, nothing else touched), the chain is laid out again to 34 bars (about 82 s), the PUNCH track is played in
(stutters, stalls, reverses, rolls), and the song is saved and dumped. Writes tools/demo_glasshouse_punch.txt; then,
without IDM_NO_DEMO:
  IDM_SONG_DUMP=glasshouse.bin pulse/build/host/idmachine-pulse_host tools/demo_glasshouse_punch.txt OUTDIR"""
import os

BPM = 100
SIX = 60000.0 / BPM / 4
L = ["# GLASSHOUSE, longer, with its PUNCH track (0.27): tools/demo_glasshouse_punch.py", "wait 2400",
     "expect songslot 9", "expect songon 1", "expect songlen 7", "expect sel 0"]
cur = [0]


def a(*xs):
    L.extend(xs)


def w(ms=40):
    a(f"wait {ms}")


def sel(t):
    if t != cur[0]:
        a(f"spin ALGO {t - cur[0]}")
        w(30)
        cur[0] = t


def tog(t, *steps):                      # (steps toggled on or off: SEQ, the track selected)
    sel(t)
    for st in steps:
        a(f"key w{st} down 100")
        w(50)
        a(f"key w{st} up")
        w(30)


def copy_to(p):
    a("press SEL")
    w(30)
    a("press HOME")
    w(30)
    a(f"key w{p} down 100")
    w(60)
    a(f"key w{p} up")
    w(30)
    a("release HOME")
    w(30)
    a("release SEL")
    w(60)
    a("tap SEQ")
    w(60)


def go(p):
    a("press HOME")
    w(30)
    a(f"key w{p} down 100")
    w(60)
    a(f"key w{p} up")
    w(30)
    a("release HOME")
    w(60)
    a("tap SEQ")
    w(60)
    a(f"expect pat {p}")


a("tap SEQ")
w(60)
# A2b (4): the groove pushed: a kick before the backbeat (3), a SNAP ghost (15), the glitch on 7, two hats out
go(1)
copy_to(4)
go(4)
tog(0, 3)
tog(1, 15)
tog(7, 7)
tog(5, 2, 9)
# A3b (5): the glitch section turned: the kick's last hit later (13 to 14), a SNAP on 6, STUTTR's three, the glitch on 7
go(2)
copy_to(5)
go(5)
tog(0, 13, 14)
tog(1, 6)
tog(2, 1)
tog(7, 7)
# A4b (6): the break barer: no kick, KALIMB's line thinned (6, 14 out), GLASSTK out
go(3)
copy_to(6)
go(6)
tog(0, 0)
tog(4, 6, 14)
tog(6, 0, 2, 4)
# A1b (7): the outro: KALIMB thinned, GLASSTK on its 1 only
go(0)
copy_to(7)
go(7)
tog(4, 6, 14)
tog(6, 2, 4)
go(0)
sel(0)
# the chain, again: 34 bars
CHAIN = [(0, 2), (1, 4), (2, 4), (3, 2), (4, 4), (5, 4), (6, 2), (2, 2), (4, 4), (5, 2), (7, 4)]
a("tap HOME")
w(60)
a("spin SELECT 4")
w(60)
a("expect page 4")
for _ in range(10):                      # (LENGTH to 0: the old chain gone)
    a("spin K4 -1")
    w(20)
a("expect songlen 0")
for p, _ in CHAIN:
    a(f"key w{p} down 100")
    w(60)
    a(f"key w{p} up")
    w(40)
a(f"expect songlen {len(CHAIN)}")
for i, (p, r) in enumerate(CHAIN):
    a("spin K1 -40")
    w(30)
    if i:
        a(f"spin K1 {i}")
        w(30)
    if r > 1:
        a(f"spin K3 {r - 1}")
        w(30)
a("spin K1 -40")
w(30)
a("tap SEL")
w(60)
a("expect songon 1")
a(f"expect songpos 0")
a("spin SELECT -4")
w(60)
BARS = sum(r for _, r in CHAIN)
# the PUNCH track (bar, 16th, PUNCH, 16ths held): 1/8 1, 1/16 2, 1/32 3, 1/64 4, STOP 5, CRUSH 8, THROW 9, WASH 10,
# REVRS 11, OCT DN 13, ROLL 16
EVENTS = [
    (1, 12, 2, 4),                       # into the groove: a 1/16 stutter
    (3, 14, 3, 2),                       # a 1/32 flick
    (4, 8, 1, 2), (4, 10, 2, 2),         # 1/8 into 1/16: the backbeat juggled
    (5, 12, 5, 2), (5, 14, 11, 2),       # a stall, reversed into the glitch section
    (6, 0, 8, 1),                        # crushed in
    (7, 6, 2, 2), (7, 14, 3, 2),         # a bounce, a flick
    (8, 12, 16, 4),                      # a roll
    (10, 0, 10, 8),                      # the break washed
    (11, 12, 5, 4),                      # stalled out of it
    (12, 0, 9, 1), (12, 14, 3, 2),       # a throw on the return, a flick
    (13, 4, 1, 2), (13, 12, 4, 4),       # 1/8 juggled, a 1/64 buzz
    (14, 6, 2, 2), (14, 14, 13, 2),      # a bounce, an octave down
    (15, 8, 11, 4), (15, 12, 16, 4),     # reversed, rolled into the turned glitch section
    (16, 0, 8, 1),                       # crushed in
    (17, 6, 2, 2), (18, 12, 3, 2),       # a bounce, a flick
    (19, 12, 5, 2), (19, 14, 11, 2),     # a stall, reversed into the second break
    (20, 0, 10, 8),                      # washed
    (21, 12, 5, 4),                      # stalled out
    (22, 0, 9, 1), (23, 12, 16, 4),      # a throw, a roll
    (24, 6, 2, 2), (25, 14, 3, 2),       # a bounce, a flick
    (26, 4, 1, 2), (26, 10, 2, 2),       # 1/8 into 1/16
    (27, 12, 4, 4),                      # a 1/64 buzz
    (28, 6, 2, 2), (28, 14, 13, 2),      # a bounce, an octave down
    (29, 12, 16, 4),                     # rolled into the outro
    (31, 14, 3, 2),                      # a flick
    (33, 12, 5, 4),                      # the last bar stalls out
]
a("tap FX", "wait 60", "spin SELECT 3", "wait 40", "tap REC", "wait 40", "expect pkrec 1")
acts = []
for bar, st, key, n in EVENTS:
    t0 = (bar * 16 + st) * SIX
    acts += [(t0 - 0.25 * SIX, f"key w{key - 1} down 100"), (t0 + (n - 0.65) * SIX, f"key w{key - 1} up")]
acts.sort()
a("tap PLAY")
now = 40.0
for t, cmd in acts:
    if t > now:
        a(f"wait {max(1, int(round(t - now)))}")
        now = t
    a(cmd)
    now += 2.0
a(f"wait {int(BARS * 16 * SIX - 0.5 * SIX - now)}", "tap PLAY", "wait 100", "tap REC", "wait 40", "expect pkrec 0")
m = {}
for bar, st, key, n in EVENTS:
    for j in range(n):
        m[bar * 16 + st + j] = m.get(bar * 16 + st + j, 0) | 1 << (key - 1)
for i in sorted(set(m) | {i + 1 for i in m} | {i - 1 for i in m if i}):
    a(f"expect spk{i} {m.get(i, 0)}")
a("tap HOME", "wait 60")
a("wav glasshouse.wav", "tap PLAY", f"wait {int(BARS * 16 * SIX + 20)}", "tap PLAY", "wait 4000", "wavstop")
# (saved into a song slot, from there dumped: GLO SONGS, K1 onto a free slot, SAVE)
a("tap GLO", "wait 80", "expect page 0", "spin K1 1", "wait 30", "spin K1 1", "wait 30", "spin K1 1", "wait 30",
  "key w1 down 100", "wait 50", "key w1 up", "wait 150", "expect songdump 0")
open(os.path.join(os.path.dirname(__file__), "demo_glasshouse_punch.txt"), "w").write("\n".join(L) + "\n")
