#!/usr/bin/env python3
"""The SCAPE tutorial: one source for the steps (as text) and the simulator script that does them.

Each step: a line of instruction for the doc, and the commands that carry it out (with checks).
Run: python3 tools/scape_tutorial.py OUTDIR  -> OUTDIR/tutorial.txt (the script; scape/tests/tutorial.txt is it with a
header), OUTDIR/steps.json (the steps, for the doc)
"""
import json, sys

CTX = ["HOME", "SEQ", "EDIT", "ENV", "LFO", "FX", "GLO"]
PAGES = {
    "HOME": ["STRATA", "MIXER", "KEY", "BRAIN", "CHANCE", "ARRANGE", "SONG"],
    "SEQ": ["ROLL", "STEP+", "LOOP", "GEN"],
    "EDIT": ["OSC", "EDGE", "VOICE"],
    "ENV": ["AMP", "PITCH"],
    "LFO": ["LFO", "SPRAY"],
    "FX": ["FX", "BREAKS"],
    "GLO": ["SONGS", "CPU"],
}
TRACK = ["BASS", "DRONE", "AIR", "CHORD", "PLUCK", "LEAD", "TEXTR", "PAD"]


class T:
    def __init__(self):
        self.lines = []
        self.sections = []
        self.ctx = "HOME"
        self.page = {c: 0 for c in CTX}
        self.glo_from = "HOME"
        self.sel = 3
        self.cur = 0
        self.wav_n = 0

    # ---- the doc
    def section(self, title, intro=""):
        self.sections.append({"title": title, "intro": intro, "steps": [], "listen": None})
        self.cmd(f"# ==== {title}")

    def step(self, text, *cmds):
        self.sections[-1]["steps"].append(text)
        self.cmd(f"# -- {text}")
        for c in cmds:
            self.cmd(c)

    def note(self, text):              # an aside in the doc (no action)
        self.sections[-1]["steps"].append("NOTE: " + text)

    def cmd(self, c):
        if isinstance(c, (list, tuple)):
            for x in c:
                self.cmd(x)
        elif c:
            self.lines.append(c)

    # ---- moves
    def tap(self, b, ms=40):
        return [f"tap {b}", f"wait {ms}"]

    def go(self, ctx, page):
        """the button for ctx, then SELECT to page"""
        out = []
        target = PAGES[ctx].index(page)
        if ctx == "GLO":
            if self.ctx != "GLO":
                out += self.tap("GLO")
                self.glo_from, self.ctx = self.ctx, "GLO"
        elif ctx == "FX":
            if self.ctx != "FX":
                out += self.tap("FX")
                self.ctx = "FX"
        elif self.ctx != ctx:
            out += self.tap(ctx)
            self.ctx = ctx
        d = target - self.page[ctx]
        if d:
            out += [f"spin SELECT {d}", "wait 40"]
            self.page[ctx] = target
        out.append(f"expect page {target}")
        return out

    def track(self, t):
        d = t - self.sel
        self.sel = t
        out = [f"spin ALGO {d}", "wait 40"] if d else []
        return out + [f"expect sel {t}"]

    def knob(self, k, n, one=False):
        """n detents on K k: one event of n (a knob that takes the size), or n single detents (one that takes a step)"""
        if n == 0:
            return []
        if one:
            return [f"turn {k} {n} 15", "wait 30"]
        return [f"spin {k} {n}", "wait 30"]

    def key(self, w, ms=60, vel=100):
        return [f"key w{w} down {vel}", f"wait {ms}", f"key w{w} up", "wait 40"]

    def sel_key(self, w):
        return ["press SEL", "wait 20"] + self.key(w) + ["release SEL", "wait 30"]

    def sel_knob(self, k, n, one=True):
        return ["press SEL", "wait 20"] + self.knob(k, n, one) + ["release SEL", "wait 30"]

    def roll_to(self, step, length):
        """ROLL K1: the cursor to step (it wraps at the length)"""
        d = step - self.cur
        self.cur = step
        return self.knob("K1", d) + [f"expect cur {step}"] if d else [f"expect cur {step}"]

    def listen(self, name, bars, bpm, note):
        ms = int(bars * 4 * 60000 / bpm)
        self.wav_n += 1
        fn = f"{self.wav_n:02d}_{name}.wav"
        self.sections[-1]["listen"] = {"file": fn, "note": note}
        self.cmd([f"wav {fn}", f"wait {ms}", "wavstop"])


def build():
    t = T()
    BPM = 124

    # ------------------------------------------------------------------ 0
    t.section("Start from nothing",
              "INIT is SCAPE with nothing written: each of the eight tracks has a sound from its family and no notes.")
    t.cmd(["wait 2400"])
    t.step("Press GLO. The SONGS page opens. Turn K1 to INIT (the top line), then press key 1 twice to load it.",
           t.go("GLO", "SONGS"), "spin K1 -20", "wait 30", t.key(0), t.key(0), "expect scene 0", "expect songat 0")
    t.step("Press GLO again to go back to HOME.", t.tap("GLO"))
    t.ctx = "HOME"
    t.cmd("expect ctx 0")

    # ------------------------------------------------------------------ 1
    t.section("Key and tempo",
              "Everything SCAPE plays is in one key and scale, so pick those first. "
              "LOCK on the KEY page is ON by default: every note you write stays in the scale.")
    t.step("Press HOME for the STRATA page. Turn K1 (KEY) to D.",
           t.go("HOME", "STRATA"), t.knob("K1", -7, one=True), "expect key 2")
    t.step("K2 (SCALE) stays on MINOR.", "expect scale 1")
    t.step(f"Turn K3 (TEMPO) to {BPM}.", t.knob("K3", BPM - 110), f"expect bpm {BPM}")
    t.step("Play a few white keys. Each plays a chord from D minor on the selected track (CHORD): key 1 is D minor, "
           "key 4 G minor, key 6 B-flat, key 7 C. That's the HiChord idea: any key sounds right.",
           t.key(0, 300), t.key(3, 300), t.key(5, 300), t.key(6, 300))

    # ------------------------------------------------------------------ 2
    t.section("Chords that fall in like comets (track 4, CHORD)",
              "The CHORD track comes first because it will lead the brain: every other track can follow its chords. "
              "INIT starts with track 4 selected.")
    t.step("Turn PRESET one click right, from NINTHS to FOURTH.",
           f"spin PRESET 1", "wait 40", "expect preset 19")
    t.step("Press SEQ and turn SELECT to LOOP. Turn K1 (STEPS) to 13. A 13-step loop at 1/8 drifts against the "
           "16-step bar. That polymeter is where a lot of the IDM feel comes from.",
           t.go("SEQ", "LOOP"), t.knob("K1", -3), "expect len 13", "expect rate 1")
    t.step("Turn SELECT back to ROLL, the piano roll. Hold SEL and turn K3 until the chord kind reads QUART "
           "(stacked fourths: open, cold, not major or minor).",
           t.go("SEQ", "ROLL"), t.sel_knob("K3", 7), "expect brush 8")
    t.step("The cursor is on step 1. Hold SEL and press key 1: a chord of fourths on D.",
           t.roll_to(0, 13), t.sel_key(0), "expect on 1", "expect notes 4")
    t.step("Turn K1 to step 5. Hold SEL, press key 7 (C).",
           t.roll_to(4, 13), t.sel_key(6), "expect notes 4")
    t.step("Turn K1 to step 9. Hold SEL, press key 4 (G).",
           t.roll_to(8, 13), t.sel_key(3))
    t.step("Turn K1 to step 12. Hold SEL, press key 6 (B-flat).",
           t.roll_to(11, 13), t.sel_key(5))
    t.step("Turn SELECT to STEP+. With the cursor still on step 12, turn K2 (CHANCE) down to 60: it plays "
           "60% of the time.",
           t.go("SEQ", "STEP+"), t.knob("K2", -8), "expect chance 60")
    t.step("Back on ROLL, turn K1 to step 5. On STEP+, turn K4 (LATE) to 2. The chord lands a little behind the beat.",
           t.go("SEQ", "ROLL"), t.roll_to(4, 13), t.go("SEQ", "STEP+"), t.knob("K4", 2), "expect late 2")
    t.step("Press PLAY to hear it. Leave it playing for the rest of the tutorial. You can edit while it runs.",
           t.tap("PLAY"), "expect playing 1")
    t.step("Press ENV and turn SELECT to PITCH. Turn K1 (PITCH) to +12 and K2 (SWOOP) to 46. Each chord now sweeps "
           "down an octave into its note, like a comet.",
           t.go("ENV", "PITCH"), t.knob("K1", 12, one=True), t.knob("K2", 3), "expect pamt 12", "expect ptime 46")
    t.step("Press LFO and turn SELECT to SPRAY. Turn K1 (SPRAY) to 70 and K2 (WIDTH) to 90. Each note of each chord "
           "now gets its own small offset and its own place in the stereo field.",
           t.go("LFO", "SPRAY"), t.knob("K1", 35), t.knob("K2", 45), "expect spray 70", "expect width 90")
    t.listen("chords", 4, BPM, "The fourths, sweeping into place, 13 steps against the bar.")

    # ------------------------------------------------------------------ 3
    t.section("A bass that moves (track 1, BASS)",
              "Most of the movement in this kind of music comes from the bass. Here it slides, jumps octaves, and later "
              "develops its own variations.")
    t.step("Turn ALGO to select track 1, BASS. (ALGO picks the track on every page.)", t.track(0))
    t.step("Turn PRESET two clicks right, from SUBSAW to ACID.", "spin PRESET 2", "wait 40", "expect preset 3")
    t.step("Press SEQ (it opens on ROLL, where you left it). A single-note track: plain keys write notes. "
           "Step 1: press key 1 (D). Turn K3 (HOLD) to 2.",
           t.go("SEQ", "ROLL"), t.roll_to(0, 16), t.key(0), "expect on 1", t.knob("K3", 1, one=True), "expect gate 2")
    bass = [(3, 7), (5, 4), (7, 2), (8, 0), (10, 2), (11, 5), (14, 6)]
    names = {0: "1", 2: "3", 4: "5", 5: "6", 6: "7", 7: "8 (D an octave up)"}
    for st, deg in bass:
        t.step(f"Turn K1 to step {st + 1}, press key {names.get(deg, deg + 1)}.",
               t.roll_to(st, 16), t.key(deg), "expect on 1", f"expect deg {deg}")
    t.step("Turn SELECT to STEP+. Go to steps 4, 8 and 11 in turn (ROLL's K1) and on each turn STEP+'s K3 (SLIDE) "
           "to ON: those notes glide into the next.",
           *[[t.go("SEQ", "ROLL"), t.roll_to(s, 16), t.go("SEQ", "STEP+"), t.knob("K3", 1), "expect slide 1"]
             for s in (3, 7, 10)])
    t.step("On step 15, turn K2 (CHANCE) to 70.",
           t.go("SEQ", "ROLL"), t.roll_to(14, 16), t.go("SEQ", "STEP+"), t.knob("K2", -6), "expect chance 70")
    t.step("Press EDIT and turn SELECT to VOICE. Turn K2 (GLIDE) to 60.",
           t.go("EDIT", "VOICE"), t.knob("K2", 5), "expect glide 60")
    t.step("Press ENV (it opens on PITCH). Turn K1 (PITCH) to -3 and K2 (SWOOP) to 12: each note scoops up from "
           "just below.",
           t.go("ENV", "PITCH"), t.knob("K1", -3, one=True), t.knob("K2", -14), "expect pamt -3", "expect ptime 12")
    t.step("Press LFO and turn SELECT to LFO. Turn K1 (SHAPE) to DRIFT and K3 (DEPTH) to 39 (TARGET stays FILTER): "
           "the filter wanders slowly on its own.",
           t.go("LFO", "LFO"), t.knob("K1", -1, one=True), "expect lshape 6", t.knob("K3", 13), "expect ldepth 39")
    t.listen("bass", 4, BPM, "Bass and chords. The bass is 16 steps, the chords 13, so they line up differently "
             "each bar.")

    # ------------------------------------------------------------------ 4
    t.section("The brain",
              "The brain is one chord the whole song follows. It's how you get chord changes without writing "
              "every part again. One track LEADS: its chords become the brain's. The others FOLLOW: "
              "MOVE shifts their whole part up or down with the chord, FIT bends each note to the nearest chord tone, "
              "BOTH does both. Single-note tracks (bass, lead) follow too. They don't need chords of their own.")
    t.step("Press HOME, turn SELECT to BRAIN. Turn K1 (LEADS) to T4 CHORD.",
           t.go("HOME", "BRAIN"), t.knob("K1", 4, one=True), "expect lead 5")
    t.step("The bass (track 1, still selected) FOLLOWS: MOVE. Leave it. When the chords go to G, the bass line "
           "plays from G.", "expect follow 1")
    t.note("Watch the bass's notes on ROLL now: they move with every chord change. What you wrote is the line "
           "over the first chord. The brain moves it.")
    t.listen("brain", 4, BPM, "The same bass line, moving with the chords.")

    # ------------------------------------------------------------------ 5
    t.section("A cell that grows (track 5, PLUCK)",
              "GEN CELLS treats each track on CELLS as a row of a grid. Every bar, each step lives or dies by its "
              "neighbours (Conway's Game of Life on your notes). The pattern keeps growing and decaying.")
    t.step("Turn ALGO to track 5, PLUCK. Turn PRESET one click right to GLASS.",
           t.track(4), "spin PRESET 1", "wait 40", "expect preset 25")
    t.step("Press SEQ, turn SELECT to LOOP. K1 (STEPS) to 7, K2 (RATE) to 1/16, K3 (OCTAVE) to 5, "
           "K4 (PLAYS) to MONO.",
           t.go("SEQ", "LOOP"), t.knob("K1", -9), "expect len 7", t.knob("K2", -1, one=True), "expect rate 0",
           t.knob("K3", 1, one=True), "expect oct 5", t.knob("K4", -2, one=True), "expect plays 0")
    t.step("Press STOP (PLAY) for a moment. Press REC: with the clock stopped, REC writes step by step. "
           "Each key writes a note and moves on one step.",
           t.tap("PLAY"), "expect playing 0", t.go("SEQ", "ROLL"), t.roll_to(0, 7), t.tap("REC"), "expect rec 1")
    t.cur = 0
    cell = [4, 7, 9, 2, 6, 11, 5]
    t.step("Press, one after another: keys 5, 8, 10, 3, 7, 12, 6. Then press REC to stop writing and PLAY to start.",
           *[t.key(w, 80) for w in cell], t.tap("REC"), "expect rec 0", t.tap("PLAY"))
    t.cur = 0
    t.step("Press ARP: it opens SEQ's GEN page. Turn K3 (DEST) to CELLS. Turn K4 (RULE) to 20 (HIGHLIFE), "
           "K1 (LOCK) to 90 and K2 (RESTART) to 8.",
           t.tap("ARP"), "expect page 3", t.knob("K3", 6, one=True), "expect gdest 6",
           t.knob("K4", -22), "expect grange 20", t.knob("K1", -5), "expect glock 90", "expect glen 8")
    t.page["SEQ"] = 3
    t.ctx = "SEQ"
    t.step("On HOME's BRAIN page, turn K2 (FOLLOWS) to FIT: the cell's notes bend to the chord tones.",
           t.go("HOME", "BRAIN"), t.knob("K2", 1, one=True), "expect follow 2")
    t.step("On LFO's SPRAY page: K1 (SPRAY) 100, K2 (WIDTH) 120.",
           t.go("LFO", "SPRAY"), t.knob("K1", 50), t.knob("K2", 60), "expect spray 100", "expect width 120")
    t.listen("cells", 8, BPM, "The glass cell, growing and decaying bar by bar.")

    # ------------------------------------------------------------------ 6
    t.section("Grit (track 7, TEXTR)",
              "A texture track does what a hi-hat would, without being one: crushed, pitched noise in odd groups.")
    t.step("Turn ALGO to track 7, TEXTR. Turn PRESET one click right to TICK.",
           t.track(6), "spin PRESET 1", "wait 40", "expect preset 37")
    t.step("SEQ → LOOP: K1 (STEPS) to 11, K3 (OCTAVE) to 6.",
           t.go("SEQ", "LOOP"), t.knob("K1", -5), "expect len 11", t.knob("K3", 1, one=True), "expect oct 6")
    tex = [(0, 12), (2, 9), (4, 13), (6, 10), (9, 11)]
    t.step("SEQ → ROLL. Write: step 1 key 13, step 3 key 10, step 5 key 14, step 7 key 11, step 10 key 12.",
           t.go("SEQ", "ROLL"),
           *[[t.roll_to(s, 11), t.key(w), "expect on 1"] for s, w in tex])
    t.step("On STEP+: step 3 RATCHET (K1) 4 and CHANCE (K2) 50; step 7 RATCHET 3; step 10 CHANCE 60.",
           t.go("SEQ", "ROLL"), t.roll_to(2, 11), t.go("SEQ", "STEP+"), t.knob("K1", 3), t.knob("K2", -10),
           "expect rat 4", "expect chance 50",
           t.go("SEQ", "ROLL"), t.roll_to(6, 11), t.go("SEQ", "STEP+"), t.knob("K1", 2), "expect rat 3",
           t.go("SEQ", "ROLL"), t.roll_to(9, 11), t.go("SEQ", "STEP+"), t.knob("K2", -8), "expect chance 60")
    t.step("EDIT → VOICE: K4 (MUTATE) to 40: the sound shifts a little every time it plays.",
           t.go("EDIT", "VOICE"), t.knob("K4", 10), "expect mutate 40")
    t.step("ENV → PITCH: PITCH -7, SWOOP 10. LFO → SPRAY: SPRAY 120, WIDTH 127.",
           t.go("ENV", "PITCH"), t.knob("K1", -7, one=True), t.knob("K2", -15), "expect pamt -7", "expect ptime 10",
           t.go("LFO", "SPRAY"), t.knob("K1", 60), t.knob("K2", 64), "expect spray 120", "expect width 127")

    # ------------------------------------------------------------------ 7
    t.section("A lead that develops itself (track 6, LEAD)",
              "GEN MOTIF works the way a composer develops a theme. Each time round it may move the phrase up or "
              "down the scale, turn it upside down, play it backwards, shift it along, or play half of it. Every "
              "RETURN times round, the theme comes back as written.")
    t.step("Turn ALGO to track 6, LEAD. Turn PRESET two clicks right to METAL.",
           t.track(5), "spin PRESET 2", "wait 40", "expect preset 32")
    t.step("SEQ → LOOP: K2 (RATE) to 1/8.", t.go("SEQ", "LOOP"), t.knob("K2", 1, one=True), "expect rate 1")
    t.step("SEQ → ROLL. Step 1 key 8, HOLD 2. Step 4 key 9. Step 7 key 12, HOLD 3. Step 13 key 10, HOLD 2.",
           t.go("SEQ", "ROLL"),
           t.roll_to(0, 16), t.key(7), t.knob("K3", 1, one=True), "expect gate 2",
           t.roll_to(3, 16), t.key(8),
           t.roll_to(6, 16), t.key(11), t.knob("K3", 2, one=True), "expect gate 3",
           t.roll_to(12, 16), t.key(9), t.knob("K3", 1, one=True), "expect gate 2")
    t.step("Press ARP (GEN). K3 (DEST) to MOTIF; K1 (LOCK) to 40, K2 (RETURN) to 4, K4 (RANGE) to 80.",
           t.tap("ARP"), t.knob("K3", 5, one=True), "expect gdest 5", t.knob("K1", -30), "expect glock 40",
           t.knob("K2", -4, one=True), "expect glen 4", t.knob("K4", 8), "expect grange 80")
    t.page["SEQ"] = 3
    t.ctx = "SEQ"
    t.step("ENV → PITCH: PITCH -12, SWOOP 30. The notes rise into place.",
           t.go("ENV", "PITCH"), t.knob("K1", -12, one=True), t.knob("K2", -5), "expect pamt -12", "expect ptime 30")
    t.step("EDIT → EDGE: K4 (DRIVE) to 32.", t.go("EDIT", "EDGE"), t.knob("K4", 8), "expect drive 32")
    t.step("HOME → BRAIN: K2 (FOLLOWS) to BOTH.",
           t.go("HOME", "BRAIN"), t.knob("K2", 2, one=True), "expect follow 3")
    t.note("Track 3 (AIR) already plays an ECHO of the lead: a third up, late, quieter. That's what its "
           "PLAYS (on LOOP) is set to. You get a second voice without writing anything.")
    t.listen("lead", 8, BPM, "The metal lead and its echo, developing every time round.")

    # ------------------------------------------------------------------ 8
    t.section("A floor under it (track 2, DRONE)")
    t.step("Turn ALGO to track 2, DRONE (the LOW sound). Its rate is 1/1: a step is a whole bar.", t.track(1),
           "expect rate 4")
    t.step("SEQ → LOOP: K1 (STEPS) to 4. SEQ → ROLL: step 1 key 1, HOLD 2; step 3 key 5, HOLD 2.",
           t.go("SEQ", "LOOP"), t.knob("K1", -12), "expect len 4",
           t.go("SEQ", "ROLL"), t.roll_to(0, 4), t.key(0), t.knob("K3", 1, one=True),
           t.roll_to(2, 4), t.key(4), t.knob("K3", 1, one=True), "expect gate 2")
    t.step("HOME → BRAIN: K2 (FOLLOWS) to BOTH.", t.go("HOME", "BRAIN"), t.knob("K2", 2, one=True),
           "expect follow 3")

    # ------------------------------------------------------------------ 9
    t.section("Mix and space",
              "Track 8 (PAD) stays empty on purpose. Leaving gaps is half the style, and it leaves room for PULSE.")
    t.step("HOME → MIXER. K1..K4 are the levels of tracks 1-4, or 5-8 when the selected track is one of those. "
           "With DRONE (track 2) selected: K2 (DRONE) down to 60, K3 (AIR) down to 40.",
           t.go("HOME", "MIXER"), t.knob("K2", -6), t.knob("K3", -11))
    t.step("Hold SEL and turn K3: AIR's SPACE (its send to the delay) up to 126.",
           ["press SEL", "wait 20"], t.knob("K3", 9), ["release SEL", "wait 30"])
    t.step("The black keys choose which tracks SHATTER breaks up (all of them at first). Press black key 1 to keep the "
           "bass whole.", t.key("x", 0) if False else ["key b0 down 100", "wait 40", "key b0 up", "wait 30"],
           "expect shin0 0")
    t.listen("full", 8, BPM, "Everything so far: the whole first pattern.")

    # ------------------------------------------------------------------ 10
    t.section("A second pattern",
              "Patterns are as on PULSE: hold HOME and press a white key to go to one (A1 is key 1). Hold HOME + SEL + "
              "a key to copy the playing pattern there.")
    t.step("Press SAVE (it keeps everything on the FM-1).", t.tap("SAVE"), "expect dirty 0")
    t.step("Hold HOME and SEL and press key 2: A1 is copied to A2. Then hold HOME and press key 2 to go there "
           "(it switches at the end of the bar).",
           ["press HOME", "wait 20", "press SEL", "wait 20"], t.key(1), ["release SEL", "wait 20", "release HOME",
                                                                          "wait 30"],
           ["press HOME", "wait 20"], t.key(1), ["release HOME", "wait 2200"], "expect pat 1")
    t.ctx, t.page["HOME"] = "HOME", 0
    t.step("In A2 the bass gets shorter: select track 1 (ALGO), SEQ → LOOP, K1 (STEPS) to 12. "
           "Now it turns over every three beats.",
           t.track(0), t.go("SEQ", "LOOP"), t.knob("K1", -4), "expect len 12")
    t.step("And the chords go up: select track 4, SEQ → ROLL. On each chord (steps 1, 5, 9, 12), hold SEL and turn "
           "K2 two clicks right: the chord moves two steps up the scale.",
           t.track(3), t.go("SEQ", "ROLL"),
           *[[t.roll_to(s, 13), t.sel_knob("K2", 2)] for s in (0, 4, 8, 11)])

    # ------------------------------------------------------------------ 11
    t.section("The arrangement",
              "ARRANGE builds the whole song from one energy curve. Tracks come in as it rises (sparsest first) and "
              "go out as it falls. It writes a chord progression for the brain and now and then switches pattern. "
              "When you like a run, print it into the song.")
    t.step("HOME → ARRANGE. K1 (SHAPE) to ARC: in, up, and back down.",
           t.go("HOME", "ARRANGE"), t.knob("K1", 2, one=True), "expect ashape 2")
    t.step("K2 (LENGTH) to 64 bars. K3 (HARMONY) to 50: how much the progression changes each time round. "
           "K4 (PATTERNS) to 40: how often it switches between A1 and A2.",
           t.knob("K2", 2, one=True), "expect alen 3", t.knob("K3", 25), "expect aharm 50", t.knob("K4", 20),
           "expect apats 40")
    t.step("Listen a while. Don't like where it's going? Tap SEL for a new plan.", "wait 6000")
    t.listen("arrange", 16, BPM, "ARRANGE on: tracks entering and leaving as the curve rises.")
    t.step("When you like it, hold SEL and press key 3: the plan is printed into patterns from A3 on, the SONG chain "
           "is written (each entry with its chord), song mode goes on, and ARRANGE switches off.",
           t.sel_key(2), "expect ashape 0", "expect songon 1", "expect songlen 8")
    t.step("HOME → SONG shows the chain: turn K1 through it, K2 changes an entry's pattern, K3 its bars. "
           "To hear it from the top: PLAY to stop, PLAY again.",
           t.go("HOME", "SONG"), t.tap("PLAY"), t.tap("PLAY"), "expect playing 1")

    # ------------------------------------------------------------------ 12
    t.section("Mutation, gaps and frost",
              "Here the song stops repeating itself.")
    t.step("HOME → CHANCE. K4 (DRIFT) to 30: every sound wanders a little, all the time.",
           t.go("HOME", "CHANCE"), t.knob("K4", 15), "expect drift 30")
    t.step("Select track 6 (LEAD). K2 (WHAT) is NOTES, K3 (WHO) TRACK, K1 (DEPTH) 48. Press any white key: the "
           "lead's notes are re-rolled. Don't like it? Tap SEL to take it back.",
           t.track(5), "expect cwhat 1", "expect cwho 0", t.key(0), "expect rollok 1")
    t.step("Press FX, turn SELECT to BREAKS. K1 (GAPS) 50: whole beats drop out. K2 (LENGTH) HALF, K3 (KEEP) BASS: "
           "the bass plays through the gaps. K4 (FREEZE) 40: now and then a grain of the sound freezes and hangs.",
           t.go("FX", "BREAKS"), t.knob("K1", 25), "expect gaps 50", "expect gaplen 2",
           t.knob("K3", 1, one=True), "expect gapkeep 1", t.knob("K4", 20), "expect freeze 40")
    t.step("Turn SELECT to FX. K2 (FEEDBK) to 64; K3 (SHATTER) to 60.",
           t.go("FX", "FX"), t.knob("K2", 4), "expect dfb 64", t.knob("K3", 15), "expect shatter 60")
    t.step("Tap FX: SHATTER on (the beat gets chopped and repeated, on the tracks you left lit on the mixer). "
           "Tap again: off. Anywhere else, hold FX for SHATTER only while you hold it.",
           t.tap("FX"), "expect shon 1")
    t.listen("shatter", 8, BPM, "SHATTER on, over the gaps and frost.")
    t.step("Tap FX again to turn SHATTER off. Then PLAY twice: the whole song from the top.", t.tap("FX"),
           "expect shon 0", t.tap("PLAY"), t.tap("PLAY"), "expect playing 1")
    t.listen("song", 66, BPM, "The whole song, 64 bars: the arrangement printed, the brain, drift, gaps and frost.")

    # ------------------------------------------------------------------ 13
    t.section("Keep it",
              "SAVE keeps the work on the FM-1. A song slot keeps a copy you can load back any time, "
              "even after loading a demo.")
    t.step("Press PLAY to stop. Press GLO: SONGS. Turn K1 down to slot 1. K2 rolls a made-up name; K3 moves the "
           "cursor and K4 spells, if you'd rather name it yourself.",
           t.tap("PLAY"), t.go("GLO", "SONGS"), "spin K1 20", "wait 30", "spin K1 -7", "wait 30", "expect entry 5")
    t.step("Press key 2 (SAVE). It's in slot 1.", t.key(1), "wait 100", "expect songs 1", "expect songat 5")
    t.cmd(["shot saved.png"])
    return t


if __name__ == "__main__":
    out = sys.argv[1]
    t = build()
    open(f"{out}/tutorial.txt", "w").write("\n".join(t.lines) + "\n")
    json.dump(t.sections, open(f"{out}/steps.json", "w"), indent=1)
    print(len(t.lines), "lines,", sum(len(s["steps"]) for s in t.sections), "steps")
