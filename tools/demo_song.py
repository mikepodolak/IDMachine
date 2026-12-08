#!/usr/bin/env python3
"""IDMachine PULSE: writes tools/demo_song.txt, the simulator script that builds the built-in demo song (four patterns
and a chain, saved into slot 1). Then:
  IDM_SONG_DUMP=song.bin pulse/build/host/idmachine-pulse_host tools/demo_song.txt out
  python3 tools/song_blob.py song.bin core/demo_song.h
"""
# builds the IDM demo script for the PULSE host simulator (not a firmware change)
L=[]
def a(*xs): L.extend(xs)
def w(ms=40): a(f"wait {ms}")
def spin(k,n,single=False):
    if n==0: return
    if single:
        for _ in range(abs(n)): a(f"spin {k} {1 if n>0 else -1}")
    else: a(f"spin {k} {n}")
    w(30)
def tog(st): a(f"key w{st} down 100"); w(50); a(f"key w{st} up"); w(30)
cur=[0]
def sel(t): spin("ALGO", t-cur[0]); cur[0]=t
SOUND0=[1,8,16,25,32,10,40,48]   # default sounds T1..T8 (index in the 64)
def sound(t,idx): sel(t); spin("PRESET", idx-SOUND0[t]); w(400)
def step_pitch(st, key, ratchet=0):
    a(f"key w{st} down 100"); w(60); a("tap EDIT"); w(40); a(f"key w{st} up"); w(40)
    if key is not None: a(f"key {key} down 100"); w(50); a(f"key {key} up"); w(40)
    if ratchet: spin("K4", ratchet, single=True)
    a("tap SEQ"); w(60)
a("wait 2400")
# tempo 100
a("tap HOME"); w(60); spin("SELECT",1); spin("K1",-28); w(100)
# EDIT on its TRIG page from now on
a("tap EDIT"); w(60); spin("SELECT",1); w(60)
a("tap SEQ"); w(60)
# T1 kick off for now (default 4 on the floor: clear it), SUB808
sound(0,0); spin("K2",-8)
# sounds
sound(1,9)    # SNAP
sound(2,50)   # STUTTR (glitch texture)
sound(3,63)   # BOWL (drone)
sound(4,46)   # KALIMB
sound(5,10)   # HAT CL
sound(6,42)   # GLASSTK
sound(7,55)   # ERROR
# T7 glass tick: 5 steps, 3 hits (5 against the bar: quintuplets), warp a little
sel(6); spin("K1",-1); spin("K2",3); spin("K4",6)
# T4 bowl: one hit, every other bar (speed 1/2)
sel(3); spin("K1",-15); tog(0); spin("SELECT",1); spin("K1",-2,single=True); spin("SELECT",-1)
# T5 kalimba: a phrase over the bar, minor: root, 5th, b7, b3, octave, 5th (keys: 12 is the root)
sel(4); spin("K1",11)
for st in (0,3,6,8,11,14): tog(st)
for st,k in zip((0,3,6,8,11,14),(12,19,22,15,24,19)): step_pitch(st,k)
# levels and the FX: sends (FX page 0), delay a little darker, reverb a bit bigger
a("tap FX"); w(60)
sel(6); spin("K1",30); spin("K2",10)          # glass: delay 60, rev 20
sel(4); spin("K1",14); spin("K2",22)          # kalimba: delay 28, rev 44
sel(3); spin("K2",40)                         # bowl: rev 80
sel(1); spin("K2",24)                         # snap: rev 48
sel(5); spin("K1",8)                          # hats: delay 16
sel(2); spin("K1",20); spin("K3",44); spin("K4",30)   # stutter: delay 40, crushed
sel(7); spin("K2",30); spin("K3",30)          # error: rev 60, a little crushed
spin("SELECT",1); w(60); spin("K3",-10); spin("K2",-5)   # DELAY: tone darker, feedback a touch less
spin("SELECT",1); w(60); spin("K1",10); spin("K2",6); spin("K4",14)   # REVERB: bigger, longer, some delay into it
spin("SELECT",1); w(60)
# glass panned by a slow triangle LFO
sel(6); a("tap LFO"); w(60); spin("K1",1,single=True); spin("K2",-1,single=True); spin("K3",20); spin("K4",18,single=True)
# pan: hats right a little, stutter left
a("tap ENV"); w(60); spin("SELECT",3); w(60)
sel(5); spin("K1",10); sel(2); spin("K1",-16)
# track levels (EDIT, TRIG, the track's VOLUME)
a("tap EDIT"); w(60)
sel(5); spin("K2",-12); sel(6); spin("K2",-8); sel(2); spin("K2",-14); sel(3); spin("K2",-6)
a("tap SEQ"); w(60)
sel(0)
a("tap HOME"); w(60); spin("SELECT",-1); w(60)    # ORBITS on screen
a("tap SEQ"); w(60)

# --- the demo song: A1 intro (as set up: glass, kalimba, bowl), A2 groove, A3 glitch, A4 break; a chain of 17 bars
def copy_to(p):
    a("press SEL"); w(30); a("press HOME"); w(30); a(f"key w{p} down 100"); w(60); a(f"key w{p} up"); w(30)
    a("release HOME"); w(30); a("release SEL"); w(60); a("tap SEQ"); w(60)
def go(p):
    a("press HOME"); w(30); a(f"key w{p} down 100"); w(60); a(f"key w{p} up"); w(30); a("release HOME"); w(60)
    a("tap SEQ"); w(60); a("expect ctx 1")
a("tap SEQ"); w(60)
copy_to(1); go(1); a("expect pat 1")
sel(0)
for st in (0,7,10,13): tog(st)
sel(1); tog(4); tog(12)
sel(5); spin("K2",12); spin("K4",8); spin("SELECT",1); spin("K3",-18); spin("SELECT",-1)
step_pitch(15,None,ratchet=2)
copy_to(2); go(2); a("expect pat 2")
sel(2); spin("K1",-9); spin("K2",2); spin("SELECT",1); spin("K1",1,single=True); spin("SELECT",-1)
sel(7); spin("K1",9); tog(15); spin("SELECT",1); spin("K3",-32); spin("SELECT",-1)
sel(5); step_pitch(7,None,ratchet=3)
go(0); a("expect pat 0")
copy_to(3); go(3); a("expect pat 3")
sel(0); tog(0)
sel(1); tog(12)
a("tap FX"); w(60); spin("SELECT",-3); w(60); a("expect page 0")   # FX: SEND
sel(1); spin("K2",30); sel(4); spin("K2",14); sel(6); spin("K2",20)
a("tap SEQ"); w(60)
go(0); a("expect pat 0")
# the chain: A1 x2, A2 x4, A3 x4, A4 x2, A2 x2, A3 x2, A1 x1
sel(0)
a("tap HOME"); w(60); spin("SELECT",4); w(60); a("expect page 4")
for p in (0,1,2,3,1,2,0):
    a(f"key w{p} down 100"); w(60); a(f"key w{p} up"); w(40)
a("expect songlen 7")
for i,r in enumerate((2,4,4,2,2,2,1)):
    spin("K1",-20); spin("K1",i); 
    if r>1: spin("K3",r-1)
a("tap SEL"); w(60); a("expect songon 1")
spin("K1",-20)
spin("SELECT",-4); w(60)                                # HOME: ORBITS
a("tap GLO"); w(80); a("expect page 0")
a("key w1 down 100"); w(50); a("key w1 up"); w(120)
a("expect songslot 1")
a("expect songdump 0")
a("tap GLO"); w(60)
a("wav demo_song.wav"); a("tap PLAY")
a("wait 41500"); a("tap PLAY"); a("wait 4000"); a("wavstop")
open(__import__('os').path.join(__import__('os').path.dirname(__file__), 'demo_song.txt'),'w').write("\n".join(L)+"\n")
