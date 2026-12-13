import glob, math, random, subprocess, sys
sys.path.insert(0, '/home/claude/idmachine/tools')
from PIL import Image, ImageDraw, ImageFont
from demo_orrery import starts, BPM
W, H = 1920, 1080
BG = (10, 19, 34); INK = (230, 236, 245); MID = (147, 163, 186); LINE = (34, 52, 79); CORAL = (255, 90, 60)
BAR = 240.0 / BPM; FPS = 1000 / 33.0
SEG, NB = starts()
SUB = ImageFont.truetype('/tmp/sz/archivo_body.ttf', 46)
LBL = ImageFont.truetype('/tmp/sz/silkscreen.ttf', 54)
BIG = ImageFont.truetype('/tmp/sz/silkscreen.ttf', 120)
CARDS = {
 'title': (None, 'Rhythm in orbit.'),
 'tracks': ('Eight tracks.\nEach one a ring.', 'Watch them come in: two, five, then eight.'),
 'speeds': ('Every ring turns\nat its own speed.', 'Here, the lead at 1, then 2, then 1/2,\nagainst a steady kick.'),
 'engines': ('Three synthesis\nengines.', 'One rhythm, played by each in turn.'),
 'shape': ('Shape every\ntrack.', 'Filter, drive, EQ, crush and sends.\nHere: a low-pass, by hand.'),
 'lfos': ('Two LFOs\nper track.', 'Mapped to nearly everything.\nHere: one on FOLD, one on DECAY.'),
 'presets': ('104 presets.', 'Thirteen families.\nEvery sound is yours to edit.'),
 'gen': ('A Turing machine\non every track.', 'GEN writes a four-note phrase.\nLocked, it repeats. Opened, it never does.'),
 'chop': ('Chop the beat\nfrom the keys.', 'Hold one key to jump there.\nHold two to loop between them.'),
 'punch': ('Punch in\neffects.', 'Sixteen of them, held from the keys.'),
 'songs': ('Chain patterns\ninto songs.', 'A break, a build, then back in.'),
 'mixer': ('A live mixer.', 'Kick and snare muted, a level pulled,\nthen a solo.'),
 'more': ('And more.', '32 user sounds. MIDI clock in and out.\nUSB audio. Backup from the browser.'),
 'end': (None, 'Free for the M-VAVE FM-1.\nmikepodolak.github.io/IDMachine')}
LABELS = {'tracks': ['2 TRACKS', '5 TRACKS', '8 TRACKS'], 'speeds': ['SPEED 1', 'SPEED 2', 'SPEED 1/2', 'SPEED 1/2'], 'chop': ['JUMP', 'LOOP'],
          'engines': ['CLASSIC', 'FM DRUM', 'NOISE'], 'shape': ['CLOSING', 'OPENING'],
          'lfos': ['LFO 1\n> FOLD', 'LFO 2\n> DECAY', 'BOTH'], 'gen': ['LOCKED', 'LOCKED', 'OPEN', 'OPEN'],
          'songs': ['BREAK', 'BUILD', 'BACK IN'], 'mixer': ['MUTE', 'LEVEL', 'SOLO']}
TX, TW = 150, 880
def tfont(title):
    for sz in range(112, 50, -2):
        f = ImageFont.truetype('/tmp/sz/archivo_title.ttf', sz)
        if ImageDraw.Draw(Image.new('L', (1, 1))).multiline_textbbox((0, 0), title, font=f, spacing=12)[2] <= TW:
            return f
    return f
def card_text(k):
    title, sub = CARDS[k]
    im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    if title is None:
        d.text((TX, 300), 'IDMachine', font=BIG, fill=INK); d.text((TX, 440), '_PULSE', font=BIG, fill=CORAL)
        d.multiline_text((TX, 620), sub, font=SUB, fill=MID, spacing=18)
        return im
    f = tfont(title)
    tb = d.multiline_textbbox((0, 0), title, font=f, spacing=12); th = tb[3] - tb[1]
    sb = d.multiline_textbbox((0, 0), sub, font=SUB, spacing=18); sh = sb[3] - sb[1]
    y = 540 - (th + 50 + sh) // 2 - tb[1]
    d.multiline_text((TX, y), title, font=f, fill=INK, spacing=12)
    d.multiline_text((TX, y + tb[3] + 50), sub, font=SUB, fill=MID, spacing=18)
    return im
CT = {k: card_text(k) for k in CARDS}
# the rings: eight, each its dots and speed
random.seed(7)
CX, CY = 1500, 540
COLS = [(255, 90, 60), (255, 176, 59), (214, 230, 64), (64, 220, 160), (0, 200, 255), (120, 120, 255), (220, 80, 255), (255, 80, 160)]
RINGS = [(110 + i * 40, [random.random() for _ in range(random.choice((2, 3, 4)))], [1, 1.5, 0.75, 0.5, 1.333, 2, 0.667, 1][i], COLS[i]) for i in range(8)]
ringbase = Image.new('RGBA', (W, H), (0, 0, 0, 0)); rd = ImageDraw.Draw(ringbase)
for r, _, _, _ in RINGS:
    rd.ellipse((CX - r, CY - r, CX + r, CY + r), outline=LINE, width=2)
rd.line((CX, CY + 60, CX, CY + 110 + 7 * 40 + 14), fill=(90, 40, 40), width=2)
def rings(t):
    im = ringbase.copy(); d = ImageDraw.Draw(im)
    for r, dots, sp, col in RINGS:
        for a0 in dots:
            a = 2 * math.pi * (a0 + t / BAR / 4 * sp)
            x, y = CX + r * math.sin(a), CY + r * math.cos(a)
            near = abs(((a / (2 * math.pi)) % 1.0) - 0.0)
            near = min(near, 1 - near)
            rr = 9 + (10 if near < 0.02 else 0)
            d.ellipse((x - rr, y - rr, x + rr, y + rr), fill=col)
    return im
def fade(im, a):
    if a >= 1.0: return im
    im = im.copy(); im.putalpha(im.getchannel('A').point(lambda v: int(v * a))); return im
def label_img(txt):
    im = Image.new('RGBA', (440, 300), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    d.multiline_text((0, 0), txt, font=LBL, fill=CORAL, spacing=14)
    return im
LI = {k: [label_img(x) for x in v] for k, v in LABELS.items()}
def seg_at(b):
    cur = SEG[0]
    for s in SEG:
        if b >= s[2]: cur = s
    return cur
frames = sorted(glob.glob('/tmp/sz/o/f*.png'))
end = int((NB * BAR - 0.08) * FPS)
frames = frames[:end]
p = subprocess.Popen(['ffmpeg', '-y', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                      '-c:v', 'libx264', '-preset', 'veryfast', '-crf', '19', '-tune', 'animation', '-pix_fmt', 'yuv420p', '/tmp/sz/video.mp4'], stdin=subprocess.PIPE)
base = Image.new('RGB', (W, H), BG); bd = ImageDraw.Draw(base)
SX = (W - 960) // 2
bd.rounded_rectangle((SX - 12, 48, SX + 972, 1032), radius=22, fill=(0, 0, 0), outline=LINE, width=2)
mark = Image.new('RGBA', (500, 50), (0, 0, 0, 0)); ImageDraw.Draw(mark).text((0, 0), 'IDMachine_PULSE', font=ImageFont.truetype('/tmp/sz/silkscreen.ttf', 26), fill=LINE)
cbase = Image.new('RGB', (W, H), BG)
for i, f in enumerate(frames):
    t = 0.08 + i / FPS; b = t / BAR
    k, kind, b0 = seg_at(b)
    age = (b - b0) * BAR
    if kind == 'card':
        fr = cbase.copy()
        a = min(1.0, age / 0.3)
        rg = fade(rings(t), min(1.0, age / 0.5)); fr.paste(rg, (0, 0), rg)
        ct = fade(CT[k], a); fr.paste(ct, (0, int((1 - a) * 30)), ct)
    else:
        fr = base.copy()
        fr.paste(Image.open(f).convert('RGB').resize((960, 960), Image.NEAREST), (SX, 60))
        if k in LI:
            j = min(int(b - b0), len(LI[k]) - 1)
            j0 = j
            while j0 > 0 and LABELS[k][j0 - 1] == LABELS[k][j]: j0 -= 1
            la = fade(LI[k][j], min(1.0, (b - b0 - j0) * BAR / 0.15))
            fr.paste(la, (SX + 960 + 60, 470), la)
        fr.paste(mark, (60, 1000), mark)
    p.stdin.write(fr.tobytes())
p.stdin.close(); p.wait()
print(len(frames), len(frames) / FPS)
