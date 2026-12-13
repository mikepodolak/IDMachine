"""IDMachine PULSE: composing a song as a simulator script, by the device's own controls (tools/demo_*.py use it).

It keeps each knob's value as the firmware has it (its defaults, its steps a detent, its limits), so a demo says what
it wants ("warp 88", "pitch +7 on step 3") and gets the turns that make it. Nothing here is a firmware change: the
script drives the simulator, which saves the song into slot 1 and dumps it (songdump) for tools/song_blob.py.
"""

import os as _os
import re as _re


def _bank():
    """the sounds as core/bank.c has them, in PRESET's order: names, and for FM DRUM and NOISE2 their sixteen"""
    src = open(_os.path.join(_os.path.dirname(__file__), "..", "core", "bank.c")).read()
    body = src[src.index("static const sound_t SOUND[NSOUND]"):]
    body = body[:body.index("\n};")]
    snd = _re.findall(r'^    \{"([^"]+)", (E_[A-Z]+), (-?\d+), \{([^}]*)\}, \{([^}]*)\}, (-?\d+)\},', body, _re.M)
    def table(name):
        t = src[src.index(name):]
        t = t[:t.index("\n};")]
        return [[int(v) for v in r.split(",")] for r in _re.findall(r"^    \{([^}]*)\},", t, _re.M)]
    fmd, nzv = table("static const uint8_t FMD_PATCH"), table("static const uint8_t NZV_PATCH")
    names, eng, ep = [], [], []
    for nm, e, _note, kn, hd, _trim in snd:
        kn, hd = [int(v) for v in kn.split(",")], [int(v) for v in hd.split(",")]
        names.append(nm)
        if e in ("E_FMD", "E_NZV"):
            P = (fmd if e == "E_FMD" else nzv)[hd[0]] + [0] * 16
            P = P[:16]
            for i, k in enumerate([1, 3, 8, 10] if e == "E_FMD" else [3, 4, 5, 7]):
                P[k] = kn[i]
            eng.append(1 if e == "E_FMD" else 2)
            ep.append(P)
        else:
            eng.append(0)
            ep.append(None)
    return names, eng, ep


SOUNDS, SOUND_ENG, SOUND_EP = _bank()
# (0.21) a track of sixteen: each engine's parameters by name (bank.c EP_NAME), and EDIT's SOUND pages (EP_PAGE)
EP_NAMES = {1: ["TUNE", "RATIO", "FINE", "INDEX", "I.DECAY", "I.SUS", "FEEDBK", "MODE", "SWEEP", "S.TIME", "DECAY",
                "DRIVE", "NOISE", "N.DECAY", "N.TONE", "CLICK"],
            2: ["TYPE", "PITCH", "FILTER", "FREQ", "RESO", "SWEEP", "S.TIME", "DECAY", "ATTACK", "DRIVE"]}
EP_PAGES = {1: [[0, 1, 3, 10], [4, 5, 6, 7], [8, 9, 2, 11], [12, 13, 14, 15]],
            2: [[0, 3, 4, 7], [2, 5, 6, 1], [8, 9, None, None]]}
EDIT_P2 = 4                              # (EP_P2: the second SOUND page's number; EP_P3, EP_P4 after it)
TRACK_SOUND = [1, 8, 16, 25, 32, 10, 40, 48]
TRACK_STEPS = [16, 16, 12, 16, 5, 16, 6, 7]
SPEEDS = ["1/4", "1/3", "1/2", "2/3", "3/4", "1", "4/3", "3/2", "2", "3", "4"]
SHAPES = ["SINE", "TRI", "SAWUP", "SAWDN", "SQUARE", "S+H", "DRIFT"]
# LFO destinations in the order DEST turns through them (DEST_ORDER)
DESTS = ["OFF", "K1", "K2", "K3", "K4"] + [f"P{i}" for i in range(1, 17)] + ["PITCH", "VOL", "CHANCE", "ATTACK", "DECAY", "ENVF", "CUT", "RES", "DRIVE",
         "EQLO", "EQMID", "EQHI", "EQFREQ", "PAN", "WIDTH", "DLY", "REV", "BITS", "RATE", "WARP", "STEPS", "FILL",
         "SPEED"]
CONDS = ["ALWAYS", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4", "FIRST", "NOT 1ST", "PREV", "NOT PRE"]
CTX_BUTTON = {"HOME": "HOME", "SEQ": "SEQ", "EDIT": "EDIT", "ENV": "ENV", "LFO": "LFO", "FX": "FX"}


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


class Track:
    def __init__(self, t):
        self.sound = TRACK_SOUND[t]
        self.steps = TRACK_STEPS[t]
        self.mask = 0x1111 if t == 0 else 0
        self.rot, self.warp, self.speed, self.arot, self.chance, self.snap = 0, 64, 5, 4, 127, 1
        self.semis, self.ratchet = 0, 1
        self.env = {"a": 0, "h": 0, "d": 0, "f": 0}
        self.filt = {"type": 0, "cut": 0, "res": 0, "drive": 0}
        self.pan, self.width = 0, 0
        self.send = {"dly": 0, "rev": 0, "bits": 0, "rate": 0}
        self.lfo = [{"shape": 0, "rate": 0, "depth": 0, "dest": 0} for _ in range(2)]
        self.ep = None                   # (0.21) a track of sixteen: its parameters (None: four knobs)
        self.lock = {}                   # (0.26) a step's own sound: step -> sound index
        self.plk = {}                    # (0.26) a step's own parameters: step -> {parameter: value}

    @property
    def eng(self):
        return SOUND_ENG[self.sound]

    def dests(self):
        """DEST's stops on this track, in order: K1..K4 on the four knobs' engines, the sixteen used on the others"""
        n = len(EP_NAMES.get(self.eng, []))
        return [d for d in DESTS if not ((d in ("K1", "K2", "K3", "K4") and self.eng) or
                                         (d[0] == "P" and d[1:].isdigit() and (not self.eng or int(d[1:]) > n)))]

    def copy(self):
        c = Track.__new__(Track)
        c.__dict__ = {k: ({a: dict(b) for a, b in v.items()} if k == "plk" else dict(v) if isinstance(v, dict) else
                          (list(v) if k == "ep" else [dict(x) for x in v]) if isinstance(v, list) else v)
                      for k, v in self.__dict__.items()}
        return c


class Song:
    def __init__(self, bpm):
        self.L = []
        self.pats = {0: [Track(t) for t in range(8)]}
        self.pat = 0
        self.level = [110] * 8
        self.cur = 0
        self.ctx = "SEQ"
        self.page = {"HOME": 0, "SEQ": 0, "EDIT": 0, "ENV": 0, "LFO": 0, "FX": 0}
        self.bus = {"time": 7, "fb": 60, "tone": 80, "spread": 90, "size": 90, "decay": 70, "damp": 60, "d2r": 0}
        self.bpm_now = 128
        self.a("wait 2400")
        self.go_ctx("SEQ")
        self.bpm(bpm)

    # ---- the plumbing
    def a(self, *xs):
        self.L.extend(xs)

    def w(self, ms=40):
        self.a(f"wait {ms}")

    def trk(self, t=None):
        return self.pats[self.pat][self.cur if t is None else t]

    def spin(self, knob, n, single=False):
        if n == 0:
            return
        if single:
            for _ in range(abs(n)):
                self.a(f"spin {knob} {1 if n > 0 else -1}")
        else:
            self.a(f"spin {knob} {n}")
        self.w(30)

    def go_ctx(self, ctx, page=None):
        if self.ctx != ctx:
            self.a(f"tap {CTX_BUTTON[ctx]}")
            self.w(60)
            self.ctx = ctx
        if page is not None and self.page[ctx] != page:
            if ctx == "EDIT":            # (its pages in their order: a track of sixteen has more SOUND pages)
                o = self.edit_order()
                self.spin("SELECT", o.index(page) - o.index(self.page[ctx]))
            else:
                self.spin("SELECT", page - self.page[ctx])
            self.page[ctx] = page
            self.w(30)

    def edit_order(self):
        e = self.trk().eng
        return [0] + [EDIT_P2 + i for i in range(len(EP_PAGES[e]) - 1)] + [1, 2, 3] if e else [0, 1, 2, 3]

    def edit_fix(self):                  # (the firmware's idm_edit_fix: a SOUND page the track hasn't, its first)
        if self.page["EDIT"] not in self.edit_order():
            self.page["EDIT"] = 0

    def sel(self, t):
        if t != self.cur:
            self.spin("ALGO", t - self.cur)
            self.cur = t
            self.edit_fix()

    def knob(self, k, cur, want, step, lo, hi, single=False):
        """turns knob k from cur to want (step a detent, lo..hi); returns where it lands"""
        want = clamp(want, lo, hi)
        n = round((want - cur) / step)
        self.spin(k, n, single)
        return clamp(cur + n * step, lo, hi)

    # ---- the whole machine
    def bpm(self, v):
        self.go_ctx("HOME", 1)
        self.bpm_now = self.knob("K1", self.bpm_now, v, 1, 60, 200)

    def delay(self, time=None, fb=None, tone=None, spread=None):
        self.go_ctx("FX", 1)
        b = self.bus
        if time is not None:
            b["time"] = self.knob("K1", b["time"], time, 1, 0, 10, single=True)
        if fb is not None:
            b["fb"] = self.knob("K2", b["fb"], fb, 2, 0, 127)
        if tone is not None:
            b["tone"] = self.knob("K3", b["tone"], tone, 2, 0, 127)
        if spread is not None:
            b["spread"] = self.knob("K4", b["spread"], spread, 2, 0, 127)

    def reverb(self, size=None, decay=None, damp=None, d2r=None):
        self.go_ctx("FX", 2)
        b = self.bus
        for k, name, v in (("K1", "size", size), ("K2", "decay", decay), ("K3", "damp", damp), ("K4", "d2r", d2r)):
            if v is not None:
                b[name] = self.knob(k, b[name], v, 2, 0, 127)

    # ---- a track
    def sound(self, t, name):
        self.sel(t)
        s = self.trk()
        idx = SOUNDS.index(name)
        self.spin("PRESET", idx - s.sound)
        self.w(1200)                     # (the overlay gone)
        s.sound = idx
        s.semis = 0                      # (a new sound: its own note)
        s.ep = list(SOUND_EP[idx]) if SOUND_EP[idx] else None
        self.edit_fix()

    # ---- (0.21) a track of sixteen: its parameters
    @staticmethod
    def _click(e, p, v, d):              # idm_ep_click: a parameter turned a click
        if e == 1 and p == 1:
            return clamp((v & ~3) + 2 + (4 if d > 0 else -4), 2, 126)
        if e == 1 and p == 7:
            return 127 if d > 0 else 0
        if e == 2 and p == 0:
            return clamp((v >> 5) + (1 if d > 0 else -1), 0, 3) * 32 + 16
        if e == 2 and p == 2:
            return clamp(v * 3 // 128 + (1 if d > 0 else -1), 0, 2) * 43 + 21
        return clamp(v + 2 * d, 0, 127)

    def _turn_param(self, e, p, k, cur, want):
        """turns knob k (parameter p) from cur to want; returns where it lands"""
        if (e == 1 and p in (1, 7)) or (e == 2 and p in (0, 2)):   # (a click a step of its own: one at a time)
            d = 1 if want > cur else -1
            while cur != want:
                nxt = self._click(e, p, cur, d)
                if nxt == cur or abs(nxt - want) >= abs(cur - want):
                    break
                cur = nxt
                self.a(f"spin {k} {d}")
            self.w(30)
            return cur
        want = clamp(want, 0, 127)
        n = round((want - cur) / 2)
        self.spin(k, n)
        return clamp(cur + 2 * n, 0, 127)

    def step_sound(self, t, st, name):
        """step st of track t its own sound (a step held in SEQ, PRESET): a hit, its own parameters gone"""
        self.sel(t)
        self.go_ctx("SEQ", 0)
        s = self.trk()
        if st >= s.steps:
            raise SystemExit(f"demo: track {t + 1}: step {st + 1} is past its {s.steps} steps")
        idx = SOUNDS.index(name)
        at = s.lock.get(st, s.sound)
        if idx == at:                    # (already its sound: a key held and let go unturned would toggle the step)
            if not s.mask >> st & 1:
                self.hits(t, [k for k in range(s.steps) if s.mask >> k & 1] + [st])
            return
        self.a(f"key w{st} down 100")
        self.w(60)
        self.spin("PRESET", idx - at)
        self.a(f"key w{st} up")
        self.w(40)
        if idx == s.sound:
            s.lock.pop(st, None)
        else:
            s.lock[st] = idx
        s.plk.pop(st, None)
        s.mask |= 1 << st

    def step_param(self, t, st, **kw):
        """step st of track t its own parameters (four at most; EDIT on the step, its SOUND pages)"""
        self.sel(t)
        self.go_ctx("SEQ", 0)
        s = self.trk()
        e = s.eng
        if not e or st in s.lock:
            raise SystemExit(f"demo: track {t + 1} step {st + 1}: no parameters of its own here")
        own = s.plk.setdefault(st, {})
        self.a(f"key w{st} down 100")
        self.w(60)
        self.a("tap EDIT")
        self.w(40)
        self.a(f"key w{st} up")
        self.w(40)
        self.ctx = "EDIT"
        for name, v in kw.items():
            name = name.replace("_", ".")
            p = EP_NAMES[e].index(name)
            if p not in own and len(own) >= 4:
                raise SystemExit(f"demo: track {t + 1} step {st + 1}: four of its own already")
            sp = next(i for i, pg in enumerate(EP_PAGES[e]) if p in pg)
            self.go_ctx("EDIT", 0 if sp == 0 else EDIT_P2 + sp - 1)
            k = EP_PAGES[e][sp].index(p)
            if p not in own and self.ep_value(e, name, v) == s.ep[p]:
                continue                 # (the track's own value already: no lock made)
            own[p] = self._turn_param(e, p, f"K{k + 1}", own.get(p, s.ep[p]), self.ep_value(e, name, v))
        s.mask |= 1 << st
        self.a("tap SEQ")
        self.w(60)
        self.ctx = "SEQ"

    def punch_song(self, events, bars):
        """the song's PUNCH track, played in: events (bar, 16th, PUNCH 1..16, 16ths held) from the chain's start; song
        mode must be on. REC, PLAY, each key pressed a little before its 16th and let go a little before its end"""
        sixteenth = 60000.0 / self.bpm_now / 4
        self.go_ctx("FX", 3)
        self.a("tap REC")
        self.w(40)
        self.a("expect pkrec 1")
        acts = []
        for bar, st, key, n in events:
            t0 = (bar * 16 + st) * sixteenth
            acts.append((t0 - 0.25 * sixteenth, f"key w{key - 1} down 100"))
            acts.append((t0 + (n - 0.65) * sixteenth, f"key w{key - 1} up"))
        acts.sort()
        self.a("tap PLAY")
        now = 40.0                       # (PLAY lands 40 ms into its tap; a key costs the simulator 2 ms)
        for t, cmd in acts:
            if t > now:
                self.a(f"wait {max(1, int(round(t - now)))}")
                now = t
            self.a(cmd)
            now += 2.0
        end = bars * 16 * sixteenth - 0.5 * sixteenth   # (stopped just before the song comes round again)
        if end > now:
            self.a(f"wait {int(end - now)}")
        self.a("tap PLAY")
        self.w(100)
        self.a("tap REC")
        self.w(40)
        self.a("expect pkrec 0")
        self.punches = list(events)
        m = {}                           # (what the track should hold: each 16th the PUNCHes on)
        for bar, st, key, n in events:
            for j in range(n):
                m[bar * 16 + st + j] = m.get(bar * 16 + st + j, 0) | 1 << (key - 1)
        for i in sorted(set(m) | {i + 1 for i in m} | {i - 1 for i in m if i}):
            self.a(f"expect spk{i} {m.get(i, 0)}")

    @staticmethod
    def ep_value(e, name, v):
        """a parameter's value: RATIO as the ratio (the nearest of the table), MODE SERIES/PARAL, TYPE and FILTER by
        name; the rest 0..127"""
        if e == 1 and name == "RATIO":
            R = [0.25, 0.5, 0.75, 1.0, 1.41, 1.5, 1.73, 2.0, 2.13, 2.5, 2.76, 3.0, 3.14, 3.5, 3.53, 4.0, 4.17, 4.5,
                 5.0, 5.41, 6.0, 6.5, 7.0, 7.13, 8.0, 8.63, 9.0, 10.0, 11.0, 12.0, 13.5, 15.0]
            return min(range(32), key=lambda i: abs(R[i] - v)) * 4 + 2
        if e == 1 and name == "MODE":
            return 127 if v == "PARAL" else 0
        if e == 2 and name == "TYPE":
            return ["WHITE", "LFSR", "METAL", "CRACKL"].index(v) * 32 + 16
        if e == 2 and name == "FILTER":
            return ["BP", "HP", "LP"].index(v) * 43 + 21
        return int(v)

    def param(self, t, **kw):
        """the track's own parameters, by name (I.DECAY as I_DECAY; RATIO=2.76, MODE="PARAL", TYPE="METAL" ...)"""
        self.sel(t)
        s = self.trk()
        e = s.eng
        if not e:
            raise SystemExit(f"demo: track {t + 1}: {SOUNDS[s.sound]} has four knobs, not parameters")
        for name, v in kw.items():
            name = name.replace("_", ".")
            p = EP_NAMES[e].index(name)
            sp = next(i for i, pg in enumerate(EP_PAGES[e]) if p in pg)
            self.go_ctx("EDIT", 0 if sp == 0 else EDIT_P2 + sp - 1)
            k = EP_PAGES[e][sp].index(p)
            s.ep[p] = self._turn_param(e, p, f"K{k + 1}", s.ep[p], self.ep_value(e, name, v))
        self.go_ctx("SEQ")

    def ring(self, t, steps=None, rot=None, warp=None):
        self.sel(t)
        self.go_ctx("SEQ", 0)
        s = self.trk()
        if steps is not None:
            s.steps = self.knob("K1", s.steps, steps, 1, 1, 16)
            s.mask &= (1 << s.steps) - 1
        if rot is not None:
            self.spin("K3", rot - s.rot)
            s.rot = rot
        if warp is not None:
            s.warp = self.knob("K4", s.warp, warp, 4, 0, 127)

    def motion(self, t, speed=None, arot=None, chance=None, snap=None):
        self.sel(t)
        self.go_ctx("SEQ", 1)
        s = self.trk()
        if speed is not None:
            s.speed = self.knob("K1", s.speed, SPEEDS.index(speed), 1, 0, 10, single=True)
        if arot is not None:
            s.arot = self.knob("K2", s.arot, arot + 4, 1, 0, 8, single=True)
        if chance is not None:
            s.chance = self.knob("K3", s.chance, chance, 4, 0, 127)
        if snap is not None:             # (SNAP: the steps pulled to the 32nds of a 4/4 bar; off for 7, 5, 14 steps)
            self.spin("K4", 1 if snap else -1)
            s.snap = 1 if snap else 0

    def hits(self, t, steps):
        """the track's hits exactly these steps (0-based), by toggling keys"""
        self.sel(t)
        self.go_ctx("SEQ", 0)
        s = self.trk()
        want = 0
        for st in steps:
            if st >= s.steps:
                raise SystemExit(f"demo: track {t + 1}: step {st + 1} is past its {s.steps} steps")
            want |= 1 << st
        for st in range(16):
            if (want ^ s.mask) >> st & 1:
                self.a(f"key w{st} down 100")
                self.w(50)
                self.a(f"key w{st} up")
                self.w(30)
        s.mask = want

    def trig(self, t, semis=None, level=None, chance=None):
        """the track's own TRIG values (EDIT, TRIG, no step held)"""
        self.sel(t)
        self.go_ctx("EDIT", 1)
        s = self.trk()
        if semis is not None:
            self.spin("K1", semis - s.semis)
            s.semis = semis
        if level is not None:
            self.level[t] = self.knob("K2", self.level[t], level, 4, 0, 127)
        if chance is not None:
            s.chance = self.knob("K3", s.chance, chance, 4, 0, 127)
        self.go_ctx("SEQ")

    def step(self, t, st, pitch=None, vol=None, chance=None, ratchet=None, cond=None, offset=None,
             dly=None, rev=None, pan=None, bits=None):
        """a step's own values (hold it, EDIT): pitch in semitones, vol and chance 0..127, ratchet 1..8, cond a
        CONDS name, offset 0..127 (64 on time); dly, rev, bits 0..127 and pan -64..63 its own FX"""
        self.sel(t)
        self.go_ctx("SEQ", 0)
        s = self.trk()
        if st >= s.steps:
            raise SystemExit(f"demo: track {t + 1}: step {st + 1} is past its {s.steps} steps")
        self.a(f"key w{st} down 100")
        self.w(60)
        self.a("tap EDIT")
        self.w(40)
        self.a(f"key w{st} up")
        self.w(40)
        self.ctx = "EDIT"
        if any(v is not None for v in (pitch, vol, chance, ratchet)):
            self.go_ctx("EDIT", 1)
            if pitch is not None:
                self.knob("K1", 0, pitch, 1, -24, 24)
            if vol is not None:
                self.knob("K2", self.level[t], vol, 4, 0, 127)
            if chance is not None:
                self.knob("K3", s.chance, chance, 4, 0, 127)
            if ratchet is not None:
                self.knob("K4", s.ratchet, ratchet, 1, 1, 8, single=True)
        if cond is not None or offset is not None:
            self.go_ctx("EDIT", 2)
            if cond is not None:
                self.knob("K1", 0, CONDS.index(cond), 1, 0, 13, single=True)
            if offset is not None:
                self.knob("K2", 64, offset, 2, 0, 127)
        if any(v is not None for v in (dly, rev, pan, bits)):
            self.go_ctx("EDIT", 3)
            if dly is not None:
                self.knob("K1", s.send["dly"], dly, 2, 0, 127)
            if rev is not None:
                self.knob("K2", s.send["rev"], rev, 2, 0, 127)
            if pan is not None:
                self.knob("K3", s.pan, pan, 2, -64, 63)
            if bits is not None:
                self.knob("K4", s.send["bits"], bits, 2, 0, 127)
        s.mask |= 1 << st
        self.a("tap SEQ")
        self.w(60)
        self.ctx = "SEQ"

    def fx(self, t, dly=None, rev=None, bits=None, rate=None):
        self.sel(t)
        self.go_ctx("FX", 0)
        s = self.trk()
        for k, name, v in (("K1", "dly", dly), ("K2", "rev", rev), ("K3", "bits", bits), ("K4", "rate", rate)):
            if v is not None:
                s.send[name] = self.knob(k, s.send[name], v, 2, 0, 127)

    def pan(self, t, pan=None, width=None):
        self.sel(t)
        self.go_ctx("ENV", 3)
        s = self.trk()
        if pan is not None:
            s.pan = self.knob("K1", s.pan, pan, 2, -64, 63)
        if width is not None:
            s.width = self.knob("K2", s.width, width, 2, -64, 63)

    def amp(self, t, attack=None, hold=None, decay=None, envf=None):
        self.sel(t)
        self.go_ctx("ENV", 0)
        e = self.trk().env
        for k, name, v, lo in (("K1", "a", attack, 0), ("K2", "h", hold, 0), ("K3", "d", decay, 0), ("K4", "f", envf, -64)):
            if v is not None:
                e[name] = self.knob(k, e[name], v, 2, lo, 127 if lo == 0 else 63)

    def filt(self, t, kind=None, cut=None, res=None, drive=None):
        """kind: OFF LP HP BP"""
        self.sel(t)
        self.go_ctx("ENV", 1)
        f = self.trk().filt
        if kind is not None:
            k = ["OFF", "LP", "HP", "BP"].index(kind)
            self.spin("K1", k - f["type"], single=True)
            if k and not f["cut"]:
                f["cut"] = 40 if k == 2 else 100
            f["type"] = k
        for kn, name, v in (("K2", "cut", cut), ("K3", "res", res), ("K4", "drive", drive)):
            if v is not None:
                f[name] = self.knob(kn, f[name], v, 2, 0, 127)

    def lfo(self, t, j, shape=None, rate=None, depth=None, dest=None):
        """LFO j (0, 1) of track t: shape a SHAPES name; rate -4 (16 bars) .. 5 (1/32), 6.. Hz; depth -63..63;
        dest a DESTS name"""
        self.sel(t)
        self.go_ctx("LFO", j)
        L = self.trk().lfo[j]
        if shape is not None:
            L["shape"] = self.knob("K1", L["shape"], SHAPES.index(shape), 1, 0, 6, single=True)
        if rate is not None:
            L["rate"] = self.knob("K2", L["rate"], rate, 1, -4, 15, single=True)
        if depth is not None:
            L["depth"] = self.knob("K3", L["depth"], depth, 2, -63, 63)
        if dest is not None:                 # (a parameter by name: "P:INDEX"; DEST stops only where the track has one)
            s = self.trk()
            if dest.startswith("P:"):
                dest = f"P{EP_NAMES[s.eng].index(dest[2:]) + 1}"
            ds = s.dests()
            cur = DESTS[L["dest"]] if DESTS[L["dest"]] in ds else "OFF"
            self.spin("K4", ds.index(dest) - ds.index(cur), single=True)
            L["dest"] = DESTS.index(dest)

    # ---- patterns and the chain
    def copy_to(self, p):
        self.go_ctx("SEQ")
        self.a("press SEL")
        self.w(30)
        self.a("press HOME")
        self.w(30)
        self.a(f"key w{p} down 100")
        self.w(60)
        self.a(f"key w{p} up")
        self.w(30)
        self.a("release HOME")
        self.w(30)
        self.a("release SEL")
        self.w(60)
        self.a("tap SEQ")
        self.w(60)
        self.pats[p] = [x.copy() for x in self.pats[self.pat]]

    def go(self, p):
        self.go_ctx("SEQ")
        self.a("press HOME")
        self.w(30)
        self.a(f"key w{p} down 100")
        self.w(60)
        self.a(f"key w{p} up")
        self.w(30)
        self.a("release HOME")
        self.w(60)
        self.a("tap SEQ")
        self.w(60)
        self.a(f"expect pat {p}")
        if p not in self.pats:
            self.pats[p] = [Track(t) for t in range(8)]
        self.pat = p

    def new_pattern(self, p):
        """the live pattern copied to p, then playing p: a variation from here"""
        self.copy_to(p)
        self.go(p)

    def verify(self):
        """expectations for every pattern and track as this script thinks they are (a check, in the script)"""
        for p in sorted(self.pats):
            self.go(p)
            for t in range(8):
                x = self.pats[p][t]
                self.sel(t)
                self.a(f"expect sound {x.sound}", f"expect steps {x.steps}", f"expect mask {x.mask}",
                       f"expect speed {x.speed}", f"expect warp {x.warp}", f"expect snap {x.snap}", f"expect snddly {x.send['dly']}",
                       f"expect sndrev {x.send['rev']}", f"expect crushb {x.send['bits']}", f"expect pan {x.pan}")
                if x.ep:
                    self.a(*[f"expect prm{i} {v}" for i, v in enumerate(x.ep[:len(EP_NAMES[x.eng])])])
                for st, idx in x.lock.items():
                    self.a(f"expect lock{st} {idx + 1}")
                for st, own in x.plk.items():
                    self.a(*[f"expect slk{st:02d}{p:02d} {v}" for p, v in own.items()])

    def chain(self, entries):
        """the song: [(pattern, repeats), ...], song mode on, from pattern 0"""
        self.go(entries[0][0])
        self.sel(0)
        self.go_ctx("HOME", 4)
        for p, _ in entries:
            self.a(f"key w{p} down 100")
            self.w(60)
            self.a(f"key w{p} up")
            self.w(40)
        self.a(f"expect songlen {len(entries)}")
        self.a("expect page 4")
        for i, (_, r) in enumerate(entries):
            for _ in range(max(20, len(entries))):   # (the cursor to the first entry, however long the chain)
                self.a("spin K1 -1")
            self.w(30)
            for _ in range(i):
                self.a("spin K1 1")
            self.w(30)
            if r > 1:
                self.spin("K3", r - 1)
        self.a("tap SEL")
        self.w(60)
        self.a("expect songon 1")
        for _ in range(20):
            self.a("spin K1 -1")
        self.w(30)
        self.go_ctx("HOME", 0)

    def save_and_render(self, wav, seconds):
        """into slot 1 (empty: at once), dumped (songdump, to $IDM_SONG_DUMP); then played from the top, recorded"""
        self.a("tap GLO")
        self.w(80)
        self.a("expect page 0")
        self.a("key w1 down 100")
        self.w(50)
        self.a("key w1 up")
        self.w(120)
        self.a("expect songslot 1")
        self.a("expect songdump 0")      # (fails on purpose: it reports the bytes written)
        self.a("tap GLO")
        self.w(60)
        self.a(f"wav {wav}")
        self.a("tap PLAY")
        self.a(f"wait {int(seconds * 1000)}")
        self.a("tap PLAY")
        self.a("wait 4000")
        self.a("wavstop")

    def write(self, path):
        open(path, "w").write("\n".join(self.L) + "\n")
