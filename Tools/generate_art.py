from PIL import Image, ImageDraw
import math, os, random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPR = os.path.join(ROOT, "Content", "Art", "Sprites")
BG = os.path.join(ROOT, "Content", "Art", "Backgrounds")
os.makedirs(SPR, exist_ok=True)
os.makedirs(BG, exist_ok=True)

RED = (217, 74, 58, 255)
RED_D = (150, 45, 38, 255)
BLUE = (58, 123, 217, 255)
BLUE_D = (36, 76, 150, 255)
SKIN = (242, 194, 155, 255)
SKIN_D = (205, 146, 104, 255)
DARK = (31, 38, 52, 255)
OUTLINE = (24, 28, 38, 255)
GOLD = (242, 193, 78, 255)
GOLD_D = (185, 132, 32, 255)
WOOD = (169, 113, 62, 255)
WOOD_D = (117, 74, 36, 255)
WOOD_L = (207, 151, 92, 255)
IRON = (122, 135, 148, 255)
IRON_L = (176, 190, 202, 255)
WHITE = (245, 244, 235, 255)
SEA = (46, 134, 171, 255)
SEA_L = (79, 179, 217, 255)

def new(w, h, scale=2):
    img = Image.new("RGBA", (w * scale, h * scale), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img), scale

def save(img, name, size=None):
    if size:
        img = img.resize(size, Image.LANCZOS)
    img.save(os.path.join(SPR, name))
    print("saved", name, img.size)

def ell(d, box, fill, outline=OUTLINE, width=3):
    d.ellipse(box, fill=fill, outline=outline, width=width)

def rect(d, box, fill, outline=OUTLINE, width=3, radius=8):
    d.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)

def poly(d, pts, fill, outline=OUTLINE, width=3):
    d.polygon(pts, fill=fill)
    if outline:
        d.line(pts + [pts[0]], fill=outline, width=width, joint="curve")

def line(d, pts, color, width=4):
    d.line(pts, fill=color, width=width, joint="curve")

# ---------------------------------------------------------------------------
# Pirates
# ---------------------------------------------------------------------------
def draw_pirate(team, captain, frame):
    W = H = 96
    img, d, s = new(W, H)
    c = RED if team == "red" else BLUE
    cd = RED_D if team == "red" else BLUE_D
    S = lambda v: int(v * s)
    bob = [0, 1, 2, 1][frame]
    arm = [0, 1, 0, -1][frame]
    # shadow
    d.ellipse([S(24), S(84), S(72), S(94)], fill=(0, 0, 0, 70))
    # legs
    rect(d, [S(36), S(66), S(46), S(87)], DARK, width=S(2), radius=S(4))
    rect(d, [S(51), S(66), S(61), S(87)], DARK, width=S(2), radius=S(4))
    # boots
    rect(d, [S(31), S(82), S(47), S(91)], (74, 54, 40, 255), width=S(2), radius=S(4))
    rect(d, [S(50), S(82), S(66), S(91)], (74, 54, 40, 255), width=S(2), radius=S(4))
    # body
    by = S(bob)
    rect(d, [S(29), S(43) + by, S(68), S(73) + by], c, width=S(3), radius=S(10))
    # belt
    rect(d, [S(29), S(62) + by, S(68), S(68) + by], WOOD_D, width=S(1), radius=S(2))
    rect(d, [S(45), S(61) + by, S(52), S(69) + by], GOLD, width=S(1), radius=S(2))
    # arms
    if captain:
        rect(d, [S(17), S(46) + by, S(29), S(56) + by + S(arm)], c, width=S(2), radius=S(5))
        rect(d, [S(68), S(46) + by, S(80), S(56) + by - S(arm)], c, width=S(2), radius=S(5))
        # hook hand
        line(d, [(S(80), S(53) + by), (S(85), S(49) + by), (S(84), S(43) + by)], IRON_L, width=S(3))
    else:
        rect(d, [S(18), S(46) + by, S(30), S(56) + by + S(arm)], c, width=S(2), radius=S(5))
        rect(d, [S(67), S(46) + by, S(79), S(56) + by - S(arm)], c, width=S(2), radius=S(5))
        ell(d, [S(15), S(52) + by + S(arm), S(24), S(61) + by + S(arm)], SKIN, width=S(2))
        ell(d, [S(72), S(52) + by - S(arm), S(81), S(61) + by - S(arm)], SKIN, width=S(2))
    # head
    hy = S(bob)
    ell(d, [S(25), S(16) + hy, S(72), S(52) + hy], SKIN, width=S(3))
    # ear
    ell(d, [S(20), S(32) + hy, S(29), S(42) + hy], SKIN_D, width=S(2))
    ell(d, [S(68), S(32) + hy, S(77), S(42) + hy], SKIN_D, width=S(2))
    # bandana
    rect(d, [S(25), S(13) + hy, S(72), S(24) + hy], c, width=S(2), radius=S(5))
    poly(d, [(S(70), S(18) + hy), (S(83), S(22) + hy + S(arm)), (S(72), S(27) + hy)], c, width=S(2))
    # face
    if captain:
        ell(d, [S(33), S(30) + hy, S(41), S(38) + hy], DARK, width=S(1))
        # eye patch on other eye
        ell(d, [S(53), S(29) + hy, S(64), S(40) + hy], DARK, width=S(2))
        line(d, [(S(31), S(24) + hy), (S(58), S(33) + hy)], DARK, width=S(2))
    else:
        ell(d, [S(34), S(30) + hy, S(42), S(38) + hy], DARK, width=S(1))
        ell(d, [S(54), S(30) + hy, S(62), S(38) + hy], DARK, width=S(1))
        ell(d, [S(36), S(31) + hy, S(39), S(34) + hy], WHITE, width=0)
        ell(d, [S(56), S(31) + hy, S(59), S(34) + hy], WHITE, width=0)
    # eyebrows
    line(d, [(S(31), S(26) + hy), (S(42), S(24) + hy)], DARK, width=S(2))
    line(d, [(S(54), S(24) + hy), (S(65), S(26) + hy)], DARK, width=S(2))
    # nose
    ell(d, [S(44), S(36) + hy, S(53), S(44) + hy], SKIN_D, width=S(2))
    # mouth
    if frame == 2:
        ell(d, [S(40), S(42) + hy, S(58), S(51) + hy], (95, 35, 35, 255), width=S(2))
    else:
        line(d, [(S(39), S(44) + hy), (S(47), S(47) + hy), (S(57), S(44) + hy)], OUTLINE, width=S(2))
    # beard stubble
    line(d, [(S(33), S(46) + hy), (S(38), S(49) + hy)], DARK, width=S(2))
    line(d, [(S(58), S(49) + hy), (S(64), S(45) + hy)], DARK, width=S(2))
    # captain hat
    if captain:
        poly(d, [(S(21), S(15) + hy), (S(30), S(2) + hy), (S(66), S(2) + hy), (S(75), S(15) + hy)], DARK, width=S(3))
        rect(d, [S(19), S(12) + hy, S(77), S(18) + hy], DARK, width=S(2), radius=S(3))
        # skull emblem
        ell(d, [S(44), S(4) + hy, S(53), S(13) + hy], GOLD, width=S(1))
        ell(d, [S(46), S(7) + hy, S(48), S(9) + hy], DARK, width=0)
        ell(d, [S(50), S(7) + hy, S(52), S(9) + hy], DARK, width=0)
    else:
        # bandana knot/tail and stripes
        rect(d, [S(32), S(15) + hy, S(65), S(18) + hy], GOLD, width=0, radius=S(1))
    save(img, f"{'captain' if captain else 'pirate'}_{team}_{frame}.png")

for team in ("red", "blue"):
    for captain in (False, True):
        for f in range(4):
            draw_pirate(team, captain, f)

def draw_skeleton():
    img, d, s = new(96, 96)
    S = lambda v: int(v * s)
    ell(d, [S(24), S(84), S(72), S(93)], (0, 0, 0, 70), outline=None, width=0)
    # crossed bones
    line(d, [(S(26), S(82)), (S(70), S(60))], WHITE, width=S(6))
    line(d, [(S(26), S(60)), (S(70), S(82))], WHITE, width=S(6))
    ell(d, [S(26), S(52), S(37), S(64)], WHITE, width=S(2))
    ell(d, [S(59), S(52), S(70), S(64)], WHITE, width=S(2))
    ell(d, [S(26), S(72), S(37), S(84)], WHITE, width=S(2))
    ell(d, [S(59), S(72), S(70), S(84)], WHITE, width=S(2))
    # skull
    ell(d, [S(26), S(20), S(70), S(60)], WHITE, width=S(3))
    rect(d, [S(35), S(52), S(61), S(68)], WHITE, width=S(3), radius=S(5))
    ell(d, [S(33), S(34), S(45), S(47)], DARK, width=S(2))
    ell(d, [S(51), S(34), S(63), S(47)], DARK, width=S(2))
    poly(d, [(S(48), S(44)), (S(44), S(53)), (S(52), S(53))], DARK, width=0)
    for x in (40, 48, 56):
        line(d, [(S(x), S(56)), (S(x), S(65))], DARK, width=S(2))
    save(img, "skeleton.png")

draw_skeleton()

# ---------------------------------------------------------------------------
# Weapons / props (all 96x96)
# ---------------------------------------------------------------------------
def draw_cherry():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    line(d, [(S(48), S(24)), (S(34), S(12)), (S(46), S(4))], (76, 145, 58, 255), width=S(4))
    line(d, [(S(48), S(24)), (S(62), S(12)), (S(52), S(4))], (76, 145, 58, 255), width=S(4))
    ell(d, [S(24), S(38), S(56), S(72)], (230, 55, 62, 255), width=S(3))
    ell(d, [S(42), S(46), S(74), S(80)], (198, 38, 48, 255), width=S(3))
    ell(d, [S(31), S(45), S(40), S(54)], (255, 150, 150, 255), width=0)
    ell(d, [S(50), S(53), S(59), S(62)], (255, 150, 150, 255), width=0)
    rect(d, [S(40), S(22), S(58), S(30)], GOLD, width=S(2), radius=S(3))
    save(img, "cherry.png")

def draw_dynamite():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    rect(d, [S(30), S(28), S(46), S(80)], (196, 58, 48, 255), width=S(3), radius=S(4))
    rect(d, [S(50), S(28), S(66), S(80)], (214, 72, 54, 255), width=S(3), radius=S(4))
    rect(d, [S(28), S(42), S(68), S(50)], WOOD_L, width=S(2), radius=S(2))
    rect(d, [S(28), S(62), S(68), S(70)], WOOD_L, width=S(2), radius=S(2))
    line(d, [(S(48), S(28)), (S(54), S(18)), (S(48), S(10))], DARK, width=S(3))
    ell(d, [S(44), S(4), S(54), S(14)], GOLD, width=S(2))
    save(img, "dynamite.png")

def draw_rum():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    rect(d, [S(40), S(10), S(56), S(28)], (88, 130, 98, 255), width=S(3), radius=S(4))
    rect(d, [S(38), S(26), S(58), S(34)], (64, 102, 76, 255), width=S(3), radius=S(3))
    poly(d, [(S(40), S(36)), (S(56), S(36)), (S(72), S(58)), (S(72), S(82)), (S(24), S(82)), (S(24), S(58))], (66, 150, 104, 255), width=S(3))
    rect(d, [S(34), S(50), S(62), S(70)], WHITE, width=S(2), radius=S(3))
    ell(d, [S(42), S(55), S(54), S(65)], (196, 58, 48, 255), width=S(2))
    save(img, "rum.png")

def draw_banana():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    pts = [(S(20), S(32)), (S(34), S(30)), (S(45), S(44)), (S(55), S(64)), (S(72), S(70)), (S(82), S(64)), (S(78), S(78)), (S(62), S(86)), (S(40), S(80)), (S(26), S(62)), (S(16), S(44))]
    poly(d, pts, GOLD, width=S(4))
    line(d, [(S(24), S(38)), (S(34), S(50)), (S(46), S(68)), (S(62), S(80))], GOLD_D, width=S(4))
    rect(d, [S(16), S(27), S(25), S(36)], (90, 62, 30, 255), width=S(2), radius=S(3))
    save(img, "banana.png")

def draw_parachute():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    # canopy
    d.pieslice([S(16), S(8), S(80), S(62)], 180, 360, fill=RED, outline=OUTLINE, width=S(3))
    d.pieslice([S(32), S(8), S(48), S(62)], 180, 360, fill=WHITE, outline=OUTLINE, width=S(2))
    d.pieslice([S(48), S(8), S(64), S(62)], 180, 360, fill=WHITE, outline=OUTLINE, width=S(2))
    line(d, [(S(18), S(34)), (S(40), S(62))], DARK, width=S(2))
    line(d, [(S(78), S(34)), (S(56), S(62))], DARK, width=S(2))
    line(d, [(S(48), S(32)), (S(48), S(62))], DARK, width=S(2))
    rect(d, [S(34), S(60), S(62), S(84)], DARK, width=S(3), radius=S(8))
    line(d, [(S(44), S(64)), (S(52), S(58))], GOLD, width=S(3))
    save(img, "parachute.png")

def draw_crate():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    rect(d, [S(14), S(20), S(82), S(84)], WOOD, width=S(4), radius=S(4))
    rect(d, [S(20), S(26), S(76), S(78)], WOOD_L, width=S(2), radius=S(2))
    line(d, [(S(20), S(26)), (S(76), S(78))], WOOD_D, width=S(5))
    line(d, [(S(76), S(26)), (S(20), S(78))], WOOD_D, width=S(5))
    for x in (18, 74):
        rect(d, [S(x), S(20), S(x + 8), S(84)], WOOD_D, width=S(2), radius=S(2))
    line(d, [(S(14), S(52)), (S(82), S(52))], WOOD_D, width=S(4))
    save(img, "crate.png")

def draw_barrel():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    pts = [(S(30), S(14)), (S(66), S(14)), (S(78), S(30)), (S(82), S(48)), (S(78), S(68)), (S(66), S(84)), (S(30), S(84)), (S(18), S(68)), (S(14), S(48)), (S(18), S(30))]
    poly(d, pts, (156, 92, 48, 255), width=S(4))
    rect(d, [S(24), S(24), S(72), S(32)], IRON, width=S(2), radius=S(3))
    rect(d, [S(18), S(44), S(78), S(53)], IRON, width=S(2), radius=S(3))
    rect(d, [S(24), S(66), S(72), S(74)], IRON, width=S(2), radius=S(3))
    ell(d, [S(38), S(34), S(58), S(64)], GOLD, width=S(2))
    line(d, [(S(48), S(38)), (S(48), S(58))], DARK, width=S(3))
    line(d, [(S(48), S(36)), (S(54), S(28))], DARK, width=S(2))
    save(img, "barrel.png")

def draw_seagull():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    # wings
    poly(d, [(S(44), S(48)), (S(10), S(22)), (S(20), S(46)), (S(38), S(58))], WHITE, width=S(3))
    poly(d, [(S(52), S(48)), (S(86), S(22)), (S(76), S(46)), (S(58), S(58))], WHITE, width=S(3))
    ell(d, [S(28), S(40), S(68), S(74)], WHITE, width=S(3))
    ell(d, [S(58), S(30), S(80), S(54)], WHITE, width=S(3))
    ell(d, [S(68), S(38), S(74), S(44)], DARK, width=S(1))
    poly(d, [(S(78), S(44)), (S(92), S(48)), (S(78), S(52))], (240, 160, 50, 255), width=S(2))
    line(d, [(S(36), S(64)), (S(30), S(76))], (240, 160, 50, 255), width=S(3))
    line(d, [(S(48), S(66)), (S(44), S(78))], (240, 160, 50, 255), width=S(3))
    save(img, "seagull.png")

def draw_mine():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    ell(d, [S(18), S(32), S(78), S(88)], (62, 72, 86, 255), width=S(4))
    for ang in range(0, 360, 45):
        a = math.radians(ang)
        x1 = 48 + math.cos(a) * 30
        y1 = 60 + math.sin(a) * 28
        x2 = 48 + math.cos(a) * 42
        y2 = 60 + math.sin(a) * 40
        line(d, [(S(x1), S(y1)), (S(x2), S(y2))], IRON_L, width=S(4))
        ell(d, [S(x2 - 3), S(y2 - 3), S(x2 + 3), S(y2 + 3)], (232, 72, 60, 255), width=S(1))
    ell(d, [S(34), S(46), S(50), S(60)], (255, 120, 100, 255), width=0)
    rect(d, [S(36), S(28), S(60), S(42)], IRON, width=S(3), radius=S(5))
    save(img, "mine.png")

def draw_cannon():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    # barrel
    poly(d, [(S(22), S(34)), (S(70), S(18)), (S(78), S(36)), (S(30), S(54))], (82, 92, 106, 255), width=S(4))
    ell(d, [S(68), S(14), S(88), S(42)], (48, 56, 68, 255), width=S(3))
    # carriage
    poly(d, [(S(28), S(50)), (S(66), S(48)), (S(64), S(72)), (S(26), S(74))], WOOD, width=S(3))
    ell(d, [S(22), S(62), S(46), S(86)], WOOD_D, width=S(4))
    ell(d, [S(48), S(62), S(72), S(86)], WOOD_D, width=S(4))
    ell(d, [S(30), S(70), S(38), S(78)], IRON_L, width=S(2))
    ell(d, [S(56), S(70), S(64), S(78)], IRON_L, width=S(2))
    # fuse
    line(d, [(S(44), S(32)), (S(52), S(24)), (S(58), S(28))], GOLD, width=S(3))
    save(img, "cannon.png")

def draw_anchor():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    ell(d, [S(38), S(8), S(58), S(28)], None, outline=IRON_L, width=S(6))
    rect(d, [S(43), S(24), S(53), S(82)], IRON, width=S(3), radius=S(3))
    rect(d, [S(28), S(34), S(68), S(42)], IRON_L, width=S(3), radius=S(4))
    # curved arms
    d.arc([S(18), S(40), S(78), S(96)], 10, 170, fill=IRON, width=S(9))
    d.arc([S(18), S(40), S(78), S(96)], 10, 170, fill=IRON_L, width=S(3))
    poly(d, [(S(16), S(68)), (S(30), S(66)), (S(22), S(82))], IRON_L, width=S(3))
    poly(d, [(S(80), S(68)), (S(66), S(66)), (S(74), S(82))], IRON_L, width=S(3))
    save(img, "anchor.png")

def draw_voodoo():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    # body
    rect(d, [S(32), S(38), S(64), S(72)], (126, 82, 150, 255), width=S(3), radius=S(12))
    rect(d, [S(22), S(44), S(34), S(60)], (126, 82, 150, 255), width=S(3), radius=S(5))
    rect(d, [S(62), S(44), S(74), S(60)], (126, 82, 150, 255), width=S(3), radius=S(5))
    rect(d, [S(36), S(68), S(46), S(86)], (96, 60, 120, 255), width=S(3), radius=S(5))
    rect(d, [S(50), S(68), S(60), S(86)], (96, 60, 120, 255), width=S(3), radius=S(5))
    # voodoo head (skull-ish doll)
    ell(d, [S(30), S(10), S(66), S(46)], (214, 178, 130, 255), width=S(3))
    ell(d, [S(36), S(22), S(44), S(31)], DARK, width=S(1))
    ell(d, [S(52), S(22), S(60), S(31)], DARK, width=S(1))
    line(d, [(S(38), S(37)), (S(48), S(33)), (S(58), S(37))], DARK, width=S(2))
    line(d, [(S(48), S(8)), (S(48), S(46))], (80, 50, 40, 255), width=S(3))
    save(img, "voodoo.png")

def draw_wave():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    pts = [(S(6), S(72)), (S(14), S(46)), (S(28), S(30)), (S(44), S(26)), (S(56), S(34)), (S(62), S(46)), (S(74), S(40)), (S(88), S(46)), (S(90), S(72))]
    poly(d, pts, SEA, width=S(4))
    d.arc([S(24), S(32), S(70), S(78)], 190, 360, fill=SEA_L, width=S(6))
    ell(d, [S(40), S(40), S(52), S(52)], WHITE, width=S(2))
    ell(d, [S(54), S(46), S(64), S(56)], WHITE, width=S(2))
    # foam
    for x in (16, 34, 52, 70):
        ell(d, [S(x), S(66), S(x + 12), S(76)], WHITE, width=S(2))
    save(img, "wave.png")

def draw_boulder():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    pts = [(S(22), S(48)), (S(32), S(22)), (S(56), S(12)), (S(78), S(26)), (S(86), S(52)), (S(72), S(78)), (S(44), S(86)), (S(24), S(72))]
    poly(d, pts, (110, 122, 132, 255), width=S(4))
    poly(d, [(S(32), S(36)), (S(52), S(22)), (S(66), S(32)), (S(48), S(44))], (150, 162, 172, 255), width=0)
    line(d, [(S(52), S(44)), (S(68), S(58)), (S(60), S(74))], (74, 84, 94, 255), width=S(3))
    line(d, [(S(30), S(58)), (S(44), S(66))], (74, 84, 94, 255), width=S(3))
    save(img, "boulder.png")

def draw_coins():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    for (cx, cy) in [(34, 36), (58, 28), (70, 52), (42, 62), (26, 68), (62, 76), (48, 46), (80, 76)]:
        ell(d, [S(cx - 11), S(cy - 11), S(cx + 11), S(cy + 11)], GOLD, width=S(2))
        ell(d, [S(cx - 6), S(cy - 6), S(cx + 6), S(cy + 6)], GOLD_D, width=S(2))
    save(img, "coins.png")

def draw_chest():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    rect(d, [S(12), S(40), S(84), S(84)], (158, 48, 42, 255), width=S(4), radius=S(6))
    # lid
    d.pieslice([S(12), S(16), S(84), S(74)], 180, 360, fill=(190, 62, 48, 255), outline=OUTLINE, width=S(4))
    rect(d, [S(12), S(44), S(84), S(52)], GOLD, width=S(3), radius=S(3))
    for x in (22, 68):
        rect(d, [S(x), S(22), S(x + 8), S(84)], GOLD, width=S(2), radius=S(2))
    rect(d, [S(41), S(44), S(55), S(62)], GOLD, width=S(3), radius=S(4))
    ell(d, [S(46), S(50), S(50), S(55)], DARK, width=0)
    save(img, "chest.png")

def draw_cannonball():
    img, d, s = new(96, 96); S = lambda v: int(v * s)
    ell(d, [S(18), S(18), S(78), S(78)], (56, 64, 78, 255), width=S(4))
    ell(d, [S(30), S(28), S(46), S(44)], (120, 132, 148, 255), width=0)
    ell(d, [S(56), S(54), S(66), S(64)], (40, 46, 58, 255), width=0)
    save(img, "cannonball.png")

for fn in (draw_cherry, draw_dynamite, draw_rum, draw_banana, draw_parachute, draw_crate, draw_barrel, draw_seagull, draw_mine, draw_cannon, draw_anchor, draw_voodoo, draw_wave, draw_boulder, draw_coins, draw_chest, draw_cannonball):
    fn()

# ---------------------------------------------------------------------------
# Effects (4 frames each)
# ---------------------------------------------------------------------------
def draw_explosion():
    for f in range(4):
        img, d, s = new(192, 192); S = lambda v: int(v * s)
        t = f / 3.0
        cx = cy = 96
        # outer smoky burst
        outer = 42 + 40 * t
        for i in range(10):
            a = i * math.pi * 2 / 10 + t * 0.6
            rr = outer * (0.75 + 0.25 * math.sin(i * 2.1))
            px = cx + math.cos(a) * rr
            py = cy + math.sin(a) * rr
            rad = 24 * (1 - 0.45 * t)
            col = (240, 110, 44, int(220 * (1 - 0.5 * t)))
            ell(d, [S(px - rad), S(py - rad), S(px + rad), S(py + rad)], col, outline=(180, 60, 30, 180), width=S(2))
        core_rad = 46 * (1 - 0.55 * t)
        ell(d, [S(cx - core_rad), S(cy - core_rad), S(cx + core_rad), S(cy + core_rad)], (255, 232, 120, int(255 * (1 - 0.35 * t))), outline=(255, 160, 50, 255), width=S(3))
        if f >= 2:
            ell(d, [S(cx - core_rad * 0.5), S(cy - core_rad * 0.5), S(cx + core_rad * 0.5), S(cy + core_rad * 0.5)], (255, 250, 210, 220), outline=None, width=0)
        save(img, f"explosion_{f}.png")

def draw_fire():
    for f in range(4):
        img, d, s = new(96, 96); S = lambda v: int(v * s)
        sway = [0, 4, -3, 2][f]
        outer = [(S(18), S(84)), (S(24), S(58)), (S(34), S(64)), (S(38), S(30 + sway)), (S(50), S(48)), (S(58), S(18 - sway)), (S(68), S(44)), (S(72), S(62)), (S(82), S(60)), (S(80), S(84))]
        poly(d, outer, (238, 92, 36, 255), outline=(170, 46, 20, 255), width=S(3))
        inner = [(S(32), S(84)), (S(38), S(66)), (S(46), S(48 - sway)), (S(54), S(62)), (S(62), S(52 + sway)), (S(66), S(84))]
        poly(d, inner, (255, 200, 70, 255), outline=(255, 140, 40, 255), width=S(2))
        ell(d, [S(42), S(68), S(58), S(84)], (255, 242, 170, 255), outline=None, width=0)
        save(img, f"fire_{f}.png")

def draw_splash():
    for f in range(3):
        img, d, s = new(96, 96); S = lambda v: int(v * s)
        t = f / 2.0
        for i in range(7):
            a = -math.pi * (0.15 + 0.7 * i / 6)
            dist = 14 + 26 * t
            px = 48 + math.cos(a) * dist
            py = 76 + math.sin(a) * dist * (0.7 + 0.5 * (1 - t))
            r = 7 * (1 - 0.3 * t)
            ell(d, [S(px - r), S(py - r), S(px + r), S(py + r)], (190, 235, 250, int(240 * (1 - 0.4 * t))), outline=(80, 165, 205, 200), width=S(1))
        save(img, f"splash_{f}.png")

draw_explosion()
draw_fire()
draw_splash()

# cloud
img, d, s = new(260, 120)
S = lambda v: int(v * s)
for (cx, cy, r) in [(70, 70, 38), (120, 52, 46), (175, 62, 42), (212, 78, 28), (45, 82, 24)]:
    ell(d, [S(cx - r), S(cy - r), S(cx + r), S(cy + r)], (238, 244, 250, 230), outline=(200, 218, 232, 230), width=S(2))
save(img, "cloud.png", (260, 120))

# ---------------------------------------------------------------------------
# Backgrounds
# ---------------------------------------------------------------------------
def gradient(draw, w, h, top, bottom):
    for y in range(h):
        t = y / max(1, h - 1)
        col = tuple(int(top[i] * (1 - t) + bottom[i] * t) for i in range(3)) + (255,)
        draw.line([(0, y), (w, y)], fill=col)

def draw_bg(name, sky_top, sky_bottom, sun, sea_far, sea_near, night=False, islands=True):
    W, H = 1280, 720
    img = Image.new("RGBA", (W, H), (0, 0, 0, 255))
    d = ImageDraw.Draw(img)
    gradient(d, W, 470, sky_top, sky_bottom)
    # sun/moon
    sx, sy, sr = 980, 150, 62
    for k in range(4):
        d.ellipse([sx - sr - k * 16, sy - sr - k * 16, sx + sr + k * 16, sy + sr + k * 16], outline=(sun[0], sun[1], sun[2], 45 - k * 9), width=8)
    d.ellipse([sx - sr, sy - sr, sx + sr, sy + sr], fill=sun + (255,))
    # stars for night
    if night:
        rnd = random.Random(7)
        for _ in range(70):
            x = rnd.randint(0, W); y = rnd.randint(0, 350); r = rnd.choice([1, 1, 2])
            d.ellipse([x - r, y - r, x + r, y + r], fill=(245, 240, 215, rnd.randint(120, 230)))
    # clouds
    rnd = random.Random(11 if not night else 17)
    for i in range(6):
        cx = rnd.randint(40, W - 160); cy = rnd.randint(60, 260)
        for j in range(4):
            r = rnd.randint(24, 46)
            d.ellipse([cx + j * 34 - r, cy - r // 2, cx + j * 34 + r, cy + r], fill=(240, 246, 252, 120 if not night else 70))
    # distant islands
    if islands:
        for (bx, bw, bh, col) in [(0, 300, 70, (52, 98, 118)), (240, 240, 48, (62, 112, 130)), (760, 320, 64, (54, 104, 124)), (1060, 260, 80, (46, 90, 112))]:
            pts = []
            for k in range(14):
                x = bx + bw * k / 13
                y = 470 - bh * (0.5 + 0.5 * math.sin(k * 0.9 + bx * 0.01))
                pts.append((x, y))
            pts += [(bx + bw, 470), (bx, 470)]
            d.polygon(pts, fill=col + (255,))
    # sea
    gradient_region = Image.new("RGBA", (W, 250), (0, 0, 0, 0))
    gd = ImageDraw.Draw(gradient_region)
    for y in range(250):
        t = y / 249
        col = tuple(int(sea_far[i] * (1 - t) + sea_near[i] * t) for i in range(3)) + (255,)
        gd.line([(0, y), (W, y)], fill=col)
    img.paste(gradient_region, (0, 470))
    # wave glints
    rnd = random.Random(3)
    for _ in range(70):
        x = rnd.randint(0, W - 60); y = rnd.randint(486, 705); ln = rnd.randint(18, 70)
        d.line([(x, y), (x + ln, y)], fill=(150, 205, 230, 80), width=2)
    img.convert("RGB").save(os.path.join(BG, name))
    print("saved bg", name, img.size)

draw_bg("bg_docks.png", (86, 172, 228), (208, 238, 248), (255, 226, 120), (70, 156, 196), (38, 112, 155), night=False)
draw_bg("bg_archipelago.png", (48, 92, 160), (244, 168, 120), (255, 190, 100), (62, 124, 154), (34, 84, 108), night=False)
draw_bg("bg_flagship.png", (18, 24, 62), (76, 58, 122), (240, 236, 205), (34, 62, 98), (18, 38, 62), night=True)

# Preview sheet for verification
sheet = Image.new("RGBA", (96 * 8, 96 * 4), (32, 44, 66, 255))
names = ["pirate_red_0.png", "captain_red_0.png", "pirate_blue_0.png", "captain_blue_0.png", "skeleton.png", "chest.png", "cherry.png", "dynamite.png",
         "rum.png", "banana.png", "parachute.png", "crate.png", "barrel.png", "seagull.png", "mine.png", "cannon.png",
         "anchor.png", "voodoo.png", "wave.png", "boulder.png", "coins.png", "explosion_1.png", "fire_0.png", "splash_1.png"]
for i, n in enumerate(names):
    p = os.path.join(SPR, n)
    if os.path.exists(p):
        im = Image.open(p).convert("RGBA").resize((96, 96), Image.LANCZOS)
        sheet.alpha_composite(im, ((i % 8) * 96, (i // 8) * 96))
sheet.save(os.path.join(ROOT, "Content", "Art", "preview_sheet.png"))
print("done")
