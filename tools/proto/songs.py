#!/usr/bin/env python3
"""IDMachine PULSE: two songs, each through two palettes (DUO). A1/B1 the new engines (FM DRUM, NOISE); A2/B2 the 0.17
bank, each sound the bank's closest to the new one (its whole grid searched: 64 sounds x knobs x notes, then refined
with PULSE's AMP decay), its level matched. Same notes, timing, mix, FX and master either way.

  python3 tools/proto/songs.py OUTDIR   (needs duo built: gcc -O2 -I base/include -I core -o duo tools/proto/duo.c -lm)
"""
import os, re, subprocess, sys, json
import numpy as np
import librosa

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else "."
DUO = os.environ.get("DUO", os.path.join(OUT, "duo"))
GRID = os.environ.get("GRID", "/tmp/ref/bank/grid.npz")
SR, HN = 44100, 7056

# ---------------------------------------------------------------- the bank's notes (for the grid's keys)
src = open(os.path.join(HERE, "..", "..", "core", "bank.c")).read()
BANK_NOTE = [int(m.group(2)) for m in re.finditer(r'\{"([A-Z0-9 &]+)",\s*E_[A-Z]+,\s*(\d+),', src)]
assert len(BANK_NOTE) == 64, len(BANK_NOTE)

class Duo:
    def __init__(self):
        self.p = subprocess.Popen([DUO, "serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    def hit(self, line):
        self.p.stdin.write((line + "\n").encode()); self.p.stdin.flush()
        return np.frombuffer(self.p.stdout.read(HN * 4), dtype=np.float32).copy()

def mel(y):
    return librosa.power_to_db(librosa.feature.melspectrogram(y=y, sr=SR, n_fft=1024, hop_length=128, n_mels=56,
                                                              fmin=30, fmax=16000) + 1e-10)
def loss(Mt, Ms):
    top = Mt.max(); T = np.maximum(Mt, top - 50)
    g = np.median((Mt[None] - Ms).reshape(len(Ms), -1), axis=1)
    S = np.maximum(Ms + g[:, None, None], top - 50)
    w = np.linspace(1.6, 0.6, T.shape[1])
    return (np.abs(T[None] - S) * w).mean(axis=(1, 2))
def rms(y, ms=100): return float(np.sqrt(np.mean(y[:int(ms / 1000 * SR)] ** 2)) + 1e-9)

_grid = None
def bank_match(duo, new_line, seed=3):
    """the bank's closest sound to a new one: (s, note, knobs, decay), its loudness ratio, the loss"""
    global _grid
    if _grid is None:
        G = np.load(GRID); _grid = (G["keys"], G["mels"])
    keys, mels = _grid
    target = duo.hit("F " + new_line); Mt = mel(target)
    L = loss(Mt, mels); rng = np.random.default_rng(seed); best = None
    for ti in np.argsort(L)[:4]:
        s, dn, *k = [int(v) for v in keys[ti]]
        cur = (1e9, None)
        for dec in (0.0,):
            line = f"B {s} {BANK_NOTE[s] + dn} {k[0]} {k[1]} {k[2]} {k[3]} {dec}"
            cur = (float(loss(Mt, mel(duo.hit(line))[None])[0]), (s, BANK_NOTE[s] + dn, k, dec))
        for it in range(160):
            s_, n_, k_, d_ = cur[1]; sc = 36 if it < 80 else 12
            kk = [int(np.clip(v + rng.normal(0, sc), 0, 127)) for v in k_]
            nn = int(np.clip(n_ + rng.integers(-2, 3), 12, 108))
            dd = d_ if rng.random() < 0.6 else float(rng.choice([0.0, 0.03, 0.05, 0.08, 0.12, 0.2, 0.35, 0.6, 1.0]))
            line = f"B {s_} {nn} {kk[0]} {kk[1]} {kk[2]} {kk[3]} {dd}"
            l = float(loss(Mt, mel(duo.hit(line))[None])[0])
            if l < cur[0]: cur = (l, (s_, nn, kk, dd))
        if best is None or cur[0] < best[0]: best = cur
    s, n, k, d = best[1]
    y = duo.hit(f"B {s} {n} {k[0]} {k[1]} {k[2]} {k[3]} {d}")
    return {"s": s, "note": n, "knob": k, "decay": d, "gain": rms(target) / rms(y), "loss": best[0]}

# ---------------------------------------------------------------- composing
class Song:
    def __init__(self, name, bpm, bars):
        self.name, self.bpm, self.bars = name, bpm, bars
        self.tracks = {}                 # t -> dict(new=line, level, pan, dly, rev, note)
        self.ev = []                     # (t16, track, pitch, vel)
        self.fx = None
    def track(self, t, new, level, pan=0.0, dly=0.0, rev=0.0, note=None):
        self.tracks[t] = dict(new=new, level=level, pan=pan, dly=dly, rev=rev)
    def pat(self, t, steps, bars, pitches=None, step=1.0, swing=0.0, vel=None, phase=0):
        """steps: 'x' a hit, 'o' softer, 'g' a ghost, 'r' two in its slot, 'R' three, '.' none; a cycle of its own
        length (polymeter) in units of `step` sixteenths, running from bar bars[0] to before bars[1]"""
        b0, b1 = bars; n = len(steps); pos = phase; i = 0; t16 = b0 * 16.0
        pit = pitches or [0]
        while t16 < b1 * 16.0 - 1e-6:
            c = steps[pos % n]
            if c != ".":
                v = {"x": 1.0, "o": 0.7, "g": 0.38, "r": 0.85, "R": 0.8}[c] * (vel or 1.0)
                p = pit[i % len(pit)]; i += 1
                reps = 2 if c == "r" else 3 if c == "R" else 1
                for r in range(reps):
                    tt = t16 + r * step / reps
                    if swing and int(round(tt * 2)) % 4 == 2 and r == 0: tt += swing   # odd 16ths, late
                    self.ev.append((tt, t, p, v * (1.0 if r == 0 else 0.75)))
            pos += 1; t16 += step
    def write(self, path, palette, matches, master=0.5):
        spb16 = 60.0 / self.bpm / 4 * SR
        secs = self.bars * 16 * 60.0 / self.bpm / 4 + 4.0
        L = [f"SONG {self.bpm} {secs:.2f} {master}", "FX " + " ".join(str(v) for v in self.fx)]
        for t, tr in sorted(self.tracks.items()):
            if palette == "new":
                L.append(f"TRACK {t} {tr['level']} {tr['pan']} {tr['dly']} {tr['rev']} 0 |F {tr['new']}")
            else:
                m = matches[t]
                lvl = tr["level"] * m["gain"]
                L.append(f"TRACK {t} {lvl:.4f} {tr['pan']} {tr['dly']} {tr['rev']} {m['decay']} |B {m['s']} {m['note']} "
                         f"{m['knob'][0]} {m['knob'][1]} {m['knob'][2]} {m['knob'][3]}")
        for tt, t, p, v in sorted(self.ev):
            L.append(f"E {int(round(tt * spb16))} {t} {p} {v:.3f}")
        open(path, "w").write("\n".join(L) + "\n")

# ================================================================ A: MERIDIAN, 128 BPM, G minor, 32 bars
def song_a():
    s = Song("MERIDIAN", 128, 32)
    s.fx = [3 / 16, 0.34, 2400, 0.7, 0.72, 1.8, 3000, 0.15]
    G = 31  # G1
    s.track(0, f"eng=0 note={G} ratio=1 index=0.7 idx_dec=0.012 sweep=2.5 sweep_t=0.012 amp_d=0.11 click=0.06", 1.0)
    s.track(1, "eng=0 note=55 ratio=2.76 index=2.3 idx_dec=0.016 fb=0.35 amp_d=0.085 click=0.12", 0.55, pan=-0.18, dly=0.12)
    s.track(2, "eng=0 note=62 ratio=1.41 index=1.4 idx_dec=0.01 amp_d=0.06 noise=0.35 noise_d=0.03 noise_f=1800 noise_q=0.9 click=0.25",
            0.62, pan=0.08, rev=0.10)
    s.track(3, "eng=1 ntype=0 freq=4200 q=2.2 amp_d=0.014", 0.32, pan=0.22)
    s.track(4, "eng=0 note=67 ratio=3.53 index=2.8 idx_dec=0.02 fb=1.0 amp_d=0.05 noise=0.12 noise_d=0.02 noise_f=5000 noise_hp=1",
            0.30, pan=0.35, dly=0.22)
    s.track(5, "eng=1 ntype=1 pitch=62 freq=2400 q=1.3 amp_d=0.03", 0.26, pan=-0.4, dly=0.25)
    s.track(6, "eng=0 note=67 ratio=1.5 index=0.7 idx_dec=0.5 idx_sus=0.5 parallel=1 amp_a=0.04 amp_h=0.1 amp_d=1.6", 0.22,
            rev=0.45, dly=0.12)
    s.track(7, f"eng=0 note={G} ratio=1 index=0.15 idx_dec=0.05 sweep=5 sweep_t=0.03 amp_d=0.32", 0.9)
    INTRO, A, B, BRK, A2, END = (0, 4), (4, 12), (12, 20), (20, 24), (24, 32), 32
    bass = [0, 0, 3, -2, 0, 5, 3, 0]
    # mid perc: a 7 against the bar, in every section
    s.pat(1, "x.x..x.", (0, 20), pitches=[0, 0, 5, 0, -2])
    s.pat(1, "x.x..x.", (24, 32), pitches=[0, 0, 5, 0, -2])
    s.pat(1, "x..x.", (20, 24), pitches=[0, 7], vel=0.6)
    # ticks: 16ths, accented, a 32nd pair now and then; quiet in the intro
    s.pat(3, "x.ox.oxgx.ox.oxr", (0, 4), vel=0.6)
    s.pat(3, "x.ox.oxgx.ox.oxr", (4, 20))
    s.pat(3, "x.ox.oxgx.ox.oRx", (24, 32))
    # low blips: the line (from A)
    s.pat(0, "x..x..x...x.x...", A, pitches=bass)
    s.pat(0, "x..x..x...x.x..x", B, pitches=bass + [7])
    s.pat(0, "x.....x.....x...", BRK, pitches=[0, -2, 3], vel=0.8)
    s.pat(0, "x..x..x...x.x.x.", A2, pitches=bass)
    # the knock: 2 and 4, ghosts
    s.pat(2, "....x..g....x...", A)
    s.pat(2, "....x..g....x.gg", B)
    s.pat(2, "....x..g....x..r", A2)
    # metal: a 5 against the bar (B on)
    s.pat(4, "x....", B, pitches=[0, 0, 2])
    s.pat(4, "x....", A2, pitches=[0, 0, 2])
    # grit: a sprinkle at each section's last bar
    for b in (11, 19, 31):
        s.pat(5, ".r..r.r.R...r.R.", (b, b + 1), pitches=[0, 5, -3, 7])
    # the tone: a chord note each two bars
    s.pat(6, "x" + "." * 31, (4, 32), pitches=[0, 3, -2, 5, 0, 3, 7, 5, 0, 3, -2, 5, 3, 0])
    # the sub: the one of each bar, groove sections
    s.pat(7, "x" + "." * 15, A, pitches=[0, 0, 3, -2])
    s.pat(7, "x" + "." * 15, B, pitches=[0, 0, 3, -2])
    s.pat(7, "x" + "." * 15, A2, pitches=[0, 0, 3, -2])
    return s

# ================================================================ B: SILT, 108 BPM, F minor, 24 bars, half time
def song_b():
    s = Song("SILT", 108, 24)
    s.fx = [3 / 8, 0.42, 1800, 0.6, 0.9, 3.4, 2200, 0.22]
    s.track(0, "eng=0 note=36 ratio=1 index=0.9 idx_dec=0.01 sweep=1.5 sweep_t=0.01 amp_d=0.13 click=0.04", 1.0)
    s.track(1, "eng=0 note=60 ratio=2.13 index=3.0 idx_dec=0.03 sweep=7 sweep_t=0.02 amp_d=0.12 fb=0.2", 0.5, pan=0.15, dly=0.18)
    s.track(2, "eng=0 note=50 ratio=1.02 index=1.6 idx_dec=0.02 sweep=6 sweep_t=0.03 amp_d=0.14 noise=0.4 noise_d=0.04 noise_f=1400 noise_q=0.8 click=0.2",
            0.7, rev=0.14)
    s.track(3, "eng=1 ntype=0 freq=3000 q=3.0 amp_d=0.016", 0.26, pan=-0.2)
    s.track(4, "eng=0 note=65 ratio=3.5 index=1.8 idx_dec=0.2 idx_sus=0.3 amp_d=0.7", 0.24, pan=-0.12, rev=0.5, dly=0.2)
    s.track(5, "eng=1 ntype=3 pitch=86 freq=2200 q=0.8 amp_d=0.2", 0.5, pan=0.3)
    s.track(6, "eng=0 note=29 ratio=1 index=0.08 idx_dec=0.2 amp_a=0.02 amp_h=0.05 amp_d=0.9", 0.75)
    s.track(7, "eng=0 note=69 ratio=4.17 index=3.2 idx_dec=0.01 fb=0.8 amp_d=0.03 click=0.2", 0.3, pan=0.4, dly=0.2)
    INTRO, M, V, OUT = (0, 4), (4, 12), (12, 20), (20, 24)
    sw = 0.12
    s.pat(6, "x" + "." * 31, (0, 24), pitches=[0, 3, -2, 0, 5, 3])
    s.pat(5, "o.g.o.gog.o.g.og", (0, 24), swing=sw, vel=0.7)
    s.pat(4, "x.....x......." + "." * 18, (0, 24), pitches=[12, 7, 10, 3, 7, 15, 12, 10], swing=sw)
    s.pat(0, "x.....x...x.....", M, pitches=[0, 0, 3, -2], swing=sw)
    s.pat(0, "x.....x...x..x..", V, pitches=[0, 0, 3, -2, 5], swing=sw)
    s.pat(1, "x..x..", M, pitches=[0, 5, 0, 7], swing=sw)
    s.pat(1, "x..x.x", V, pitches=[0, 5, 0, 7, 3], swing=sw)
    s.pat(2, "........x.....g.", M, swing=sw)
    s.pat(2, "........x....gx.", V, swing=sw)
    s.pat(3, "x.ox.gx.x.ox.gxo", M, swing=sw)
    s.pat(3, "x.ox.gxrx.ox.gxR", V, swing=sw)
    for b in (11, 15, 19):
        s.pat(7, "............RRrR", (b, b + 1), pitches=[0, 3, 7, 12])
    s.pat(0, "x...............", OUT, pitches=[0, -2], vel=0.8)
    return s

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    duo = Duo()
    for song, tag in ((song_a(), "A"), (song_b(), "B")):
        cache = os.path.join(OUT, f"match_{tag}.json")
        if os.path.exists(cache):
            matches = {int(k): v for k, v in json.load(open(cache)).items()}
        else:
            matches = {}
            for t, tr in sorted(song.tracks.items()):
                matches[t] = bank_match(duo, tr["new"], seed=t)
                print(f"{song.name} T{t + 1}: bank sound {matches[t]['s']} note {matches[t]['note']} knobs {matches[t]['knob']} "
                      f"decay {matches[t]['decay']} gain {matches[t]['gain']:.2f} loss {matches[t]['loss']:.2f}", flush=True)
            json.dump(matches, open(cache, "w"), indent=1)
        for pal, n in (("new", "1"), ("current", "2")):
            path = os.path.join(OUT, f"{tag}{n}.txt")
            song.write(path, pal, matches)
            subprocess.run([DUO, "song", path, os.path.join(OUT, f"{tag}{n}_{song.name}_{'NEW' if pal == 'new' else 'CURRENT'}.wav")])
