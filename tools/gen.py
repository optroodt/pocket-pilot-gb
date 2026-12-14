#!/usr/bin/env python3
"""Generates all graphics for Pocket Pilot as GBDK-2020 C sources.

  python3 tools/gen.py        (run from the project root)

Outputs src/gfx_*.c, src/gfx.h and preview PNGs in preview/.
"""
import math, os, sys
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
import plane3d as p3

ROOT = os.path.join(os.path.dirname(__file__), '..')
SRC = os.path.join(ROOT, 'src')
PREV = os.path.join(ROOT, 'preview')
os.makedirs(PREV, exist_ok=True)

# ------------------------------------------------------------ helpers -------
CH = {'.': 0, '-': 1, '+': 2, '#': 3}

def tile_from_ascii(rows):
    rows = [r for r in rows]
    assert len(rows) == 8, rows
    a = np.zeros((8, 8), np.uint8)
    for y, r in enumerate(rows):
        assert len(r) == 8, (r, rows)
        for x, c in enumerate(r):
            a[y, x] = CH[c]
    return a

def parse_tiles(text):
    """Blocks separated by blank lines; first line of a block is NAME."""
    out = {}
    for block in text.strip().split('\n\n'):
        lines = [l.strip() for l in block.strip().split('\n')]
        out[lines[0]] = tile_from_ascii(lines[1:9])
    return out

def tile_bytes(a):
    """8x8 array of colour indices -> 16 bytes of 2bpp GB tile data."""
    b = []
    for y in range(8):
        lo = hi = 0
        for x in range(8):
            v = int(a[y, x])
            lo |= (v & 1) << (7 - x)
            hi |= ((v >> 1) & 1) << (7 - x)
        b += [lo, hi]
    return b

def c_array(name, data, per_line=16, static=False, bank=False):
    s = ''
    if bank:
        s += f'BANKREF({name})\n'
    s += f'{"static " if static else ""}const uint8_t {name}[{len(data)}] = {{\n'
    for i in range(0, len(data), per_line):
        s += '  ' + ','.join(f'0x{v:02X}' for v in data[i:i + per_line]) + ',\n'
    s += '};\n'
    return s

def sprite8x16_bytes(frame, cols, rows):
    """frame HxW -> bytes ordered per 8x16 sprite (column major): top tile, bottom tile."""
    out = []
    for c in range(cols):
        for r in range(rows):
            for half in range(2):
                y0 = r * 16 + half * 8
                out += tile_bytes(frame[y0:y0 + 8, c * 8:c * 8 + 8])
    return out

# ------------------------------------------------------------ font ----------
FONT_SRC = r"""
A .###. #...# #...# ##### #...# #...# #...#
B ####. #...# #...# ####. #...# #...# ####.
C .###. #...# #.... #.... #.... #...# .###.
D ####. #...# #...# #...# #...# #...# ####.
E ##### #.... #.... ####. #.... #.... #####
F ##### #.... #.... ####. #.... #.... #....
G .###. #...# #.... #.### #...# #...# .####
H #...# #...# #...# ##### #...# #...# #...#
I .###. ..#.. ..#.. ..#.. ..#.. ..#.. .###.
J ..### ...#. ...#. ...#. ...#. #..#. .##..
K #...# #..#. #.#.. ##... #.#.. #..#. #...#
L #.... #.... #.... #.... #.... #.... #####
M #...# ##.## #.#.# #.#.# #...# #...# #...#
N #...# #...# ##..# #.#.# #..## #...# #...#
O .###. #...# #...# #...# #...# #...# .###.
P ####. #...# #...# ####. #.... #.... #....
Q .###. #...# #...# #...# #.#.# #..#. .##.#
R ####. #...# #...# ####. #.#.. #..#. #...#
S .#### #.... #.... .###. ....# ....# ####.
T ##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..
U #...# #...# #...# #...# #...# #...# .###.
V #...# #...# #...# #...# #...# .#.#. ..#..
W #...# #...# #...# #.#.# #.#.# #.#.# .#.#.
X #...# #...# .#.#. ..#.. .#.#. #...# #...#
Y #...# #...# .#.#. ..#.. ..#.. ..#.. ..#..
Z ##### ....# ...#. ..#.. .#... #.... #####
0 .###. #...# #..## #.#.# ##..# #...# .###.
1 ..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###.
2 .###. #...# ....# ...#. ..#.. .#... #####
3 ##### ...#. ..#.. ...#. ....# #...# .###.
4 ...#. ..##. .#.#. #..#. ##### ...#. ...#.
5 ##### #.... ####. ....# ....# #...# .###.
6 ..##. .#... #.... ####. #...# #...# .###.
7 ##### ....# ...#. ..#.. .#... .#... .#...
8 .###. #...# #...# .###. #...# #...# .###.
9 .###. #...# #...# .#### ....# ...#. .##..
! ..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#..
' ..#.. ..#.. .#... ..... ..... ..... .....
- ..... ..... ..... .###. ..... ..... .....
. ..... ..... ..... ..... ..... .##.. .##..
, ..... ..... ..... ..... .##.. ..#.. .#...
: ..... .##.. .##.. ..... .##.. .##.. .....
/ ....# ....# ...#. ..#.. .#... #.... #....
? .###. #...# ....# ...#. ..#.. ..... ..#..
< ...#. ..#.. .#... #.... .#... ..#.. ...#.
> .#... ..#.. ...#. ....# ...#. ..#.. .#...
( ...#. ..#.. .#... .#... .#... ..#.. ...#.
) .#... ..#.. ...#. ...#. ...#. ..#.. .#...
+ ..... ..#.. ..#.. ##### ..#.. ..#.. .....
] #.... ##... ###.. ####. ###.. ##... #....
[ ....# ...## ..### .#### ..### ...## ....#
^ ..... ..#.. .###. ##### ..... ..... .....
_ ..... ##### .###. ..#.. ..... ..... .....
"""

def build_font(fg, bg):
    glyphs = {}
    for line in FONT_SRC.strip().split('\n'):
        ch, *rows = line.split(' ')
        a = np.full((8, 8), bg, np.uint8)
        for y, r in enumerate(rows):
            for x, c in enumerate(r):
                if c == '#':
                    a[y, x + 1] = fg
        glyphs[ch] = a
    return glyphs

# icon glyphs (full 8x8, drawn with '#'=fg '.'=bg '+'=dark grey)
ICONS = {
    # throttle bar segments: 4/4 .. 0/4
    '#': ["........", "########", "##.##.##", "########", "########", "##.##.##", "########", "........"],
    '$': ["........", "########", "##.##..#", "######.#", "######.#", "##.##..#", "########", "........"],
    '%': ["........", "########", "##.#...#", "####...#", "####...#", "##.#...#", "########", "........"],
    '&': ["........", "########", "##.....#", "##.....#", "##.....#", "##.....#", "########", "........"],
    '*': ["........", "########", "#......#", "#......#", "#......#", "#......#", "########", "........"],
    # plane icon
    '@': ["........", "........", "#.......", "##..#...", "########", ".#######", "...##...", "........"],
    # map line and airport dot
    '=': ["........", "........", "........", "########", "........", "........", "........", "........"],
    '"': ["........", "..####..", ".######.", "########", ".######.", "..####..", "........", "........"],
    # gear-down wheel icon
    ';': ["...##...", "...##...", "..####..", ".##..##.", ".#....#.", ".##..##.", "..####..", "........"],
    # solid block (bg colour) & full fg
    '\\': ["########"] * 8,
}

FONT_CHARS = [chr(c) for c in range(32, 96)]   # 64 glyph slots -> BG tiles 128..191

def font_tiles(fg=0, bg=3):
    g = build_font(fg, bg)
    tiles = []
    for ch in FONT_CHARS:
        if ch in ICONS:
            a = np.zeros((8, 8), np.uint8)
            for y, r in enumerate(ICONS[ch]):
                for x, c in enumerate(r):
                    a[y, x] = fg if c == '#' else (2 if c == '+' else bg)
            tiles.append(a)
        elif ch in g:
            tiles.append(g[ch])
        else:
            tiles.append(np.full((8, 8), bg, np.uint8))
    return tiles

# ------------------------------------------------------------ scenery -------
SCENERY = r"""
SKY
--------
--------
--------
--------
--------
--------
--------
--------

CLOUD_TL
--------
--------
--------
-----...
---.....
--......
-.......
-.......

CLOUD_TM
--------
----..--
--......
-.......
........
........
........
........

CLOUD_TR
--------
--------
-.------
...-----
.....---
......--
.......-
.......-

CLOUD_BL
-.......
........
-.......
-.......
--......
----....
--------
--------

CLOUD_BM
........
........
........
........
........
........
-...--..
--------

CLOUD_BR
.......-
........
.......-
.......-
......--
....----
--------
--------

GRASS_TIPS
--------
--------
--------
--------
--------
--------
-+---+-+
++-+-+++

GRASS
++++++++
+#+++#++
++++++++
+++#++++
++++++#+
+#++++++
++++#+++
++++++++

GRASS_FLAT
++++++++
++++++++
+#++++#+
++++++++
+++#++++
++++++++
#+++++#+
++++++++

DIRT
#+##+###
########
##+###+#
########
+###+###
########
###+##+#
########

RWY
########
++++++++
++++++++
++++++++
########
+#+++#++
++++++++
++#+++++

RWY_DASH
########
++++++++
+......+
++++++++
########
+#+++#++
++++++++
++#+++++

RWY_THR
########
..++..++
..++..++
..++..++
########
+#+++#++
++++++++
++#+++++

RWY_LIGHT
--------
--------
--------
---##---
--#..#--
---##---
----#---
----#---

TREE_T
--------
--------
---###--
--#+++#-
-#+++++#
-#++#++#
#+++++#+
#++#+++#

TREE_B
#++++++#
-#+#++#-
--##+#--
---#+#--
---#+#--
---#+#--
--#+++#-
-+-+-+-+

PINE_T
--------
---##---
---##---
--#++#--
--#++#--
-#++++#-
-#++#+#-
#++++++#

PINE_B
--#++#--
-#++++#-
-#+#++#-
#++++++#
########
---##---
---##---
-+-##-+-

BUSH
--------
--------
--------
---##---
-##++##-
#++++++#
#+#++#+#
########

HOUSE_TL
--------
--------
-------#
------#+
-----#++
----#+++
---#++++
--######

HOUSE_TR
--------
--------
#-------
+#------
++#-----
+++#----
++++#---
######--

HOUSE_BL
--#.....
--#.##..
--#.#+..
--#.##..
--#.....
--#.....
--#.....
-+######

HOUSE_BR
.....#--
.###.#--
.#.#.#--
.#.#.#--
.#.#.#--
.#.#.#--
.#.#.#--
######+-

BLD_A_TL
########
#-------
#-------
#-##-##-
#-##-##-
#-------
#-------
#-##-##-

BLD_A_TR
########
-------#
-------#
-##-##-#
-##-##-#
-------#
-------#
-##-##-#

BLD_A_L
#-##-##-
#-------
#-------
#-##-##-
#-##-##-
#-------
#-------
#-##-##-

BLD_A_R
-##-##-#
-------#
-------#
-##-##-#
-##-##-#
-------#
-------#
-##-##-#

BLD_B_TL
########
#+++++++
#+..+..+
#+..+..+
#+++++++
#+..+..+
#+..+..+
#+++++++

BLD_B_TR
########
+++++++#
+..+..+#
+..+..+#
+++++++#
+..+..+#
+..+..+#
+++++++#

BLD_B_L
#+..+..+
#+..+..+
#+++++++
#+..+..+
#+..+..+
#+++++++
#+..+..+
#+..+..+

BLD_B_R
+..+..+#
+..+..+#
+++++++#
+..+..+#
+..+..+#
+++++++#
+..+..+#
+..+..+#

TOWER_ANT
--------
--------
---#----
---#----
---#----
--###---
-#...#--
-#...#--

TOWER_CAB
#######-
#.#.#.#-
#######-
-#####--
--#..#--
--#..#--
--#..#--
--#..#--

TOWER_SHAFT
--#..#--
--#..#--
--#..#--
--#..#--
--#+.#--
--#..#--
--#..#--
--#..#--

TERM_ROOF_L
--------
--------
--------
--------
--------
---#####
--#+++++
--######

TERM_ROOF
--------
--------
--------
--------
--------
########
++++++++
########

TERM_ROOF_R
--------
--------
--------
--------
--------
#####---
+++++#--
######--

TERM_WALL_L
--#.....
--#.#+#+
--#.#+#+
--#.#+#+
--#.....
--#.....
--#.....
-+######

TERM_WALL
........
#+#+#+#+
#+#+#+#+
#+#+#+#+
........
...#####
...#+.+#
########

TERM_WALL_R
.....#--
#+#+.#--
#+#+.#--
#+#+.#--
.....#--
.....#--
.....#--
######+-

HANGAR_TL
--------
--------
--------
-----###
---##...
--#.....
-#......
-#......

HANGAR_TM
--------
--------
########
........
........
........
........
........

HANGAR_TR
--------
--------
--------
###-----
...##---
.....#--
......#-
......#-

HANGAR_BL
#.......
#..#####
#..#++++
#..#++++
#..#++++
#..#++++
#..#++++
########

HANGAR_BM
........
########
++++++++
+#+#+#+#
++++++++
+#+#+#+#
++++++++
########

HANGAR_BR
.......#
#####..#
++++#..#
++++#..#
++++#..#
++++#..#
++++#..#
########

WINDSOCK
--------
-#------
-##..+.-
-#.+..+-
-#------
-#------
-#------
-#------

MILL_T
--#-----
---#--#-
----##--
---#..#-
--#.##.#
-#-#..#-
---#..#-
---#..#-

MILL_B
--#....#
--#....#
--#.##.#
--#.#+.#
-#..#+..#
-#..#+..#
-#..#+..#
#########

"""


# ------------------------------------------------------------ other sprites -
def shadow_tiles():
    """16x16 sprite (2 x 8x16) with a flat ellipse in the bottom rows."""
    a = np.zeros((16, 16), np.uint8)
    rows = {12: (4, 12), 13: (1, 15), 14: (2, 14)}
    for y, (x0, x1) in rows.items():
        a[y, x0:x1] = 3
    return a

def small_shadow_tiles():
    a = np.zeros((16, 16), np.uint8)
    rows = {13: (4, 12), 14: (5, 11)}
    for y, (x0, x1) in rows.items():
        a[y, x0:x1] = 3
    return a

def explosion_frames():
    rng = np.random.default_rng(7)
    frames = []
    for k, (r_out, r_in) in enumerate(((7, 3), (11, 6), (14, 10), (15, 13))):
        a = np.zeros((32, 32), np.uint8)
        blobs = rng.uniform(-1, 1, (14, 2)) * (r_out * 0.55)
        for y in range(32):
            for x in range(32):
                dx, dy = x - 15.5, y - 17.5
                best = 99
                for bx, by in blobs:
                    d = math.hypot(dx - bx, dy - by * 0.8)
                    best = min(best, d)
                rr = r_out * 0.55
                if best < rr:
                    core = best / rr
                    if k == 0:
                        a[y, x] = 1 if core < 0.6 else 2
                    elif k == 1:
                        a[y, x] = 1 if core < 0.35 else (2 if core < 0.8 else 3)
                    elif k == 2:
                        a[y, x] = 2 if core < 0.5 else 3
                    else:
                        a[y, x] = 3 if (core > 0.55 and (x + y) % 2 == 0) else (2 if core < 0.55 else 0)
        # outline the fire with black for readability
        frames.append(p3.outline(a) if k < 2 else a)
    return frames

def puff_tiles():
    """8x16 sprite: a small dust puff in rows 5..10 (1 = white fill, 2 = dark outline)."""
    pat = ["........"] * 5 + ["..2222..", ".211112.", "21111112", "21111112", ".211112.", "..2222.."] + ["........"] * 5
    return np.array([[int(c) if c != '.' else 0 for c in r] for r in pat], np.uint8)

# ------------------------------------------------------------ main ----------
def main():
    # ---- plane frames ----
    PITCHES = list(range(-5, 6))
    NT = 12
    NR = 12
    def lowest(f):
        ys = np.nonzero(f.any(axis=1))[0]
        return int(ys.max())

    def emit_frames(fname, arrname, frames):
        data = []
        for f in frames:
            data += sprite8x16_bytes(f, 5, 2)
        with open(os.path.join(SRC, fname), 'w') as fh:
            fh.write('// generated by tools/gen.py - do not edit\n#pragma bank 255\n#include <gbdk/platform.h>\n#include <stdint.h>\n\n')
            fh.write(c_array(arrname, data, bank=True))
        return len(data)

    lows_up, lows_dn = [], []
    for kind in p3.KINDS:
        pitch_frames = []
        for gear in (False, True):
            for p in PITCHES:
                pitch_frames.append(p3.render(pitch=math.radians(p * 5), gear=gear, kind=kind))
        turn_frames = []
        for gear in (False, True):
            for i in range(NT):
                t = i / NT
                e = 0.5 - 0.5 * math.cos(math.pi * t)
                turn_frames.append(p3.render(yaw=math.pi * e, roll=math.radians(80) * math.sin(math.pi * t),
                                             elev=math.radians(30) * math.sin(math.pi * t), gear=gear, kind=kind))
        roll_frames = []
        for gear in (False, True):
            for i in range(NR):
                roll_frames.append(p3.render(roll=2 * math.pi * i / NR, gear=gear, kind=kind))
        p3.to_png(pitch_frames + turn_frames + roll_frames, 12, os.path.join(PREV, f'frames_{kind}.png'), scale=4)
        lows_up.append(lowest(pitch_frames[PITCHES.index(0)]))
        lows_dn.append(lowest(pitch_frames[len(PITCHES) + PITCHES.index(0)]))
        emit_frames(f'gfx_{kind}_pitch.c', f'{kind}_pitch_tiles', pitch_frames)
        emit_frames(f'gfx_{kind}_turn.c', f'{kind}_turn_tiles', turn_frames)
        emit_frames(f'gfx_{kind}_roll.c', f'{kind}_roll_tiles', roll_frames)
    print('lowest rows gear up', lows_up, 'gear down', lows_dn)

    # ---- BG tiles ----
    font = font_tiles(fg=0, bg=3)
    sc = parse_tiles(fix_scenery(SCENERY))
    names = list(sc.keys())
    bg = font + [sc[n] for n in names]
    assert len(bg) <= 128, len(bg)
    bgdata = []
    for t in bg:
        bgdata += tile_bytes(t)

    # ---- extra sprite tiles ----
    spr = []
    sh = shadow_tiles()
    spr += sprite8x16_bytes(sh, 2, 1)
    sh2 = small_shadow_tiles()
    spr += sprite8x16_bytes(sh2, 2, 1)
    expl = explosion_frames()
    for e in expl:
        spr += sprite8x16_bytes(e, 4, 2)
    pf = puff_tiles()
    spr += sprite8x16_bytes(pf, 1, 1)

    with open(os.path.join(SRC, 'gfx_tiles.c'), 'w') as fh:
        fh.write('// generated by tools/gen.py - do not edit\n#pragma bank 255\n#include <gbdk/platform.h>\n#include <stdint.h>\n\n')
        fh.write('BANKREF(gfx_tiles_bank)\n')
        fh.write(c_array('bg_tiles', bgdata))
        fh.write(c_array('spr_tiles', spr))

    with open(os.path.join(SRC, 'gfx.h'), 'w') as fh:
        fh.write('// generated by tools/gen.py - do not edit\n#ifndef GFX_H\n#define GFX_H\n#include <gbdk/platform.h>\n#include <stdint.h>\n\n')
        fh.write('BANKREF_EXTERN(gfx_tiles_bank)\nextern const uint8_t bg_tiles[];\nextern const uint8_t spr_tiles[];\n')
        for kind in p3.KINDS:
            for grp in ('pitch', 'turn', 'roll'):
                fh.write(f'BANKREF_EXTERN({kind}_{grp}_tiles)\nextern const uint8_t {kind}_{grp}_tiles[];\n')
        fh.write(f'\n#define PLANE_TYPES {len(p3.KINDS)}u\n')
        fh.write(f'#define BG_TILE_BASE 128u\n#define BG_TILE_COUNT {len(bg)}u\n')
        fh.write(f'#define SPR_TILE_COUNT {len(spr)//16}u\n')
        fh.write(f'#define PLANE_FRAME_BYTES 320u\n#define PITCH_MIN ({PITCHES[0]})\n#define PITCH_MAX ({PITCHES[-1]})\n#define PITCH_COUNT {len(PITCHES)}u\n')
        fh.write(f'#define TURN_FRAMES {NT}u\n#define ROLL_FRAMES {NR}u\n')
        fh.write('#define PLANE_LOWS_GEARUP {' + ','.join(map(str, lows_up)) + '}\n')
        fh.write('#define PLANE_LOWS_GEARDN {' + ','.join(map(str, lows_dn)) + '}\n\n')
        for i, n in enumerate(names):
            fh.write(f'#define T_{n} {128 + len(font) + i}u\n')
        fh.write('\n// sprite tile layout (8x16 mode, indices in sprite VRAM)\n')
        fh.write('#define SPT_PLANE_A 0u\n#define SPT_PLANE_B 20u\n#define SPT_EXTRA 40u\n')
        fh.write('#define SPT_SHADOW (SPT_EXTRA+0u)\n#define SPT_SHADOW_S (SPT_EXTRA+4u)\n#define SPT_EXPL (SPT_EXTRA+8u)\n#define SPT_PUFF (SPT_EXTRA+8u+64u)\n')
        fh.write('#endif\n')

    # previews
    sheet = Image.new('RGB', (16 * 9 * 4, ((len(bg) + 15) // 16) * 9 * 4), (255, 0, 255))
    for i, t in enumerate(bg):
        im = Image.new('RGB', (8, 8))
        im.putdata([p3.PAL[v] for v in t.ravel()])
        sheet.paste(im.resize((32, 32), Image.NEAREST), ((i % 16) * 36, (i // 16) * 36))
    sheet.save(os.path.join(PREV, 'bg_tiles.png'))
    ex = [np.pad(e, ((0, 0), (4, 4))) for e in expl]
    p3.to_png([np.pad(e, ((0, 0), (0, 0))) [:, :40] if e.shape[1] >= 40 else np.pad(e, ((0, 0), (0, 40 - e.shape[1])))[:32] for e in ex], 4,
              os.path.join(PREV, 'explosion.png'))
    print('bg tiles', len(bg), 'sprite extra tiles', len(spr) // 16)

def fix_scenery(text):
    # MILL_B has a 9-wide row in the source art; trim rows to 8 columns
    out = []
    for line in text.split('\n'):
        s = line.strip()
        if s and set(s) <= set('.-+#') and len(s) > 8:
            s = s[:8]
        out.append(s)
    return '\n'.join(out)

if __name__ == '__main__':
    main()
