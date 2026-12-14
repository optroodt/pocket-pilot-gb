"""Tiny 3D renderer that turns a low-poly airliner into 4-colour Game Boy sprite frames.

Colour indices in the output frames:
  0 = transparent, 1 = white, 2 = dark grey, 3 = black
"""
import math
import numpy as np
from PIL import Image, ImageDraw

FW, FH = 40, 32          # frame size in pixels (5x2 sprites of 8x16)
SS = 8                   # supersampling factor

# ---------------------------------------------------------------- model ----
def ring(x, cy, r, n=12, sx=1.0):
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        pts.append((x, cy + r * math.cos(a), r * math.sin(a) * sx))
    return pts

def build_model(gear):
    faces = []   # (list of 3D points, material)
    # fuselage profile: x, centre-y, radius
    prof = [
        (-16.5, 2.6, 0.4),
        (-15.0, 2.2, 1.3),
        (-12.0, 1.3, 2.2),
        (-8.0, 0.3, 2.7),
        (-4.0, 0.0, 2.9),
        (8.0, 0.0, 2.9),
        (11.5, -0.1, 2.75),
        (13.5, -0.3, 2.3),
        (15.0, -0.6, 1.6),
        (16.2, -0.9, 0.8),
        (16.8, -1.1, 0.1),
    ]
    rings = [ring(x, cy, r) for x, cy, r in prof]
    n = len(rings[0])
    for a, b in zip(rings, rings[1:]):
        for i in range(n):
            j = (i + 1) % n
            faces.append(([a[i], a[j], b[j], b[i]], 'body'))
    # wings (low wing, swept, slight dihedral) – top and bottom surfaces
    for s in (1, -1):
        root_le, root_te = (4.0, -1.8, 1.5 * s), (-4.5, -1.8, 1.5 * s)
        tip_le, tip_te = (-4.0, -0.6, 14.0 * s), (-7.0, -0.6, 14.0 * s)
        faces.append(([root_le, tip_le, tip_te, root_te], 'wing'))
        # engines: short cylinders hanging under the wing
        ex, ez = 5.5, 5.8 * s
        eng = [ring(x, -3.6, r, n=8) for x, r in ((ex - 7.0, 0.9), (ex - 6.0, 1.45), (ex - 1.0, 1.5), (ex, 1.4))]
        for e in eng:
            for k in range(len(e)):
                e[k] = (e[k][0], e[k][1], e[k][2] + ez)
        for a, b in zip(eng, eng[1:]):
            for i in range(8):
                j = (i + 1) % 8
                faces.append(([a[i], a[j], b[j], b[i]], 'engine'))
        faces.append((list(reversed(eng[-1])), 'intake'))
        # pylon
        faces.append(([(ex - 2.0, -2.2, ez), (ex - 5.5, -2.0, ez), (ex - 5.0, -2.8, ez), (ex - 1.5, -2.8, ez)], 'wing'))
        # horizontal stabiliser
        faces.append(([(-12.5, 1.8, 0.5 * s), (-16.0, 2.4, 6.5 * s), (-17.6, 2.4, 6.5 * s), (-16.0, 1.8, 0.5 * s)], 'wing'))
    # vertical fin
    faces.append(([(-9.5, 2.4, 0), (-15.2, 10.0, 0), (-17.4, 10.0, 0), (-16.6, 2.6, 0)], 'fin'))
    if gear:
        for s in (1, -1):
            z = 2.6 * s
            faces.append(([(-3.2, -2.0, z), (-2.2, -2.0, z), (-2.2, -6.6, z), (-3.2, -6.6, z)], 'strut'))
            w = ring(-2.7, -7.0, 1.5, n=8)
            faces.append(([(p[1] * 0 + p[0] + (p[2]) , p[1], z) for p in [(x, y, zz) for x, y, zz in w]], 'tire'))
        faces.append(([(12.2, -2.2, 0), (13.1, -2.2, 0), (13.1, -6.4, 0), (12.2, -6.4, 0)], 'strut'))
        w = ring(12.6, -7.0, 1.3, n=8)
        faces.append(([(p[0] + p[2], p[1], 0) for p in w], 'tire'))
    return faces

# windows: points on the side of the fuselage (both sides)
def window_points():
    pts = []
    for x in np.arange(-9.0, 11.0, 2.0):
        for s in (1, -1):
            pts.append(((x, 0.9, 2.7 * s), 'win'))
    for s in (1, -1):
        pts.append(((14.0, 0.3, 1.9 * s), 'cock'))
        pts.append(((14.8, 0.1, 1.5 * s), 'cock'))
    return pts

# ------------------------------------------------------------- transform ---
def rot_matrix(pitch, yaw, roll, elev=0.0):
    """roll about body x, then yaw about world y, then pitch about world z."""
    cr, sr = math.cos(roll), math.sin(roll)
    cy, sy = math.cos(yaw), math.sin(yaw)
    cp, sp = math.cos(pitch), math.sin(pitch)
    R_roll = np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])
    R_yaw = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    R_pitch = np.array([[cp, -sp, 0], [sp, cp, 0], [0, 0, 1]])
    ce, se = math.cos(elev), math.sin(elev)
    R_cam = np.array([[1, 0, 0], [0, ce, -se], [0, se, ce]])
    return R_cam @ R_pitch @ R_yaw @ R_roll

LIGHT = np.array([0.25, 0.9, 0.45]); LIGHT /= np.linalg.norm(LIGHT)

def render(pitch=0.0, yaw=0.0, roll=0.0, gear=False, elev=0.0, cx=20.0, cy=15.5, windows=True):
    R = rot_matrix(pitch, yaw, roll, elev)
    faces = build_model(gear)
    drawn = []
    for pts, mat in faces:
        P = np.array(pts) @ R.T
        # normal
        if len(P) >= 3:
            nrm = np.cross(P[1] - P[0], P[2] - P[0])
            ln = np.linalg.norm(nrm)
            nrm = nrm / ln if ln > 1e-9 else np.array([0, 0, 1.0])
        depth = P[:, 2].mean()
        drawn.append((depth, P, nrm, mat))
    drawn.sort(key=lambda t: t[0])
    img = Image.new('P', (FW * SS, FH * SS), 0)
    d = ImageDraw.Draw(img)
    for depth, P, nrm, mat in drawn:
        # two sided lighting: face the viewer
        n = nrm if nrm[2] >= 0 else -nrm
        lit = float(np.dot(n, LIGHT))
        if mat == 'body':
            c = 1 if lit > 0.05 else 2
        elif mat == 'wing':
            c = 1 if lit > 0.35 else 2
        elif mat == 'fin':
            c = 2
        elif mat == 'engine':
            c = 1 if lit > 0.45 else 2
        elif mat == 'intake':
            c = 3
        elif mat in ('strut', 'tire'):
            c = 3
        else:
            c = 2
        poly = [((cx + p[0]) * SS, (cy - p[1]) * SS) for p in P]
        d.polygon(poly, fill=c)
    big = np.array(img)
    small = downsample(big)
    if windows:
        Rw = R
        for (p, kind) in window_points():
            q = np.array(p) @ Rw.T
            # only windows on the side facing the viewer
            side = np.array([0, 0, 1.0 if p[2] > 0 else -1.0]) @ Rw.T
            if side[2] < 0.55:
                continue
            x = int(round(cx + q[0] - 0.5)); y = int(round(cy - q[1] - 0.5))
            if 0 <= x < FW and 0 <= y < FH and small[y, x] != 0:
                small[y, x] = 3 if kind == 'cock' else 2
    return outline(small)

def downsample(big):
    h, w = FH, FW
    out = np.zeros((h, w), np.uint8)
    for y in range(h):
        for x in range(w):
            blk = big[y * SS:(y + 1) * SS, x * SS:(x + 1) * SS].ravel()
            cov = np.count_nonzero(blk)
            if cov < SS * SS * 0.42:
                continue
            vals = np.bincount(blk[blk > 0], minlength=4)
            # thin black details win early (gear, intakes)
            if vals[3] >= SS * SS * 0.25:
                out[y, x] = 3
            else:
                out[y, x] = int(np.argmax(vals[1:]) + 1)
    return out

def outline(a):
    h, w = a.shape
    o = a.copy()
    for y in range(h):
        for x in range(w):
            if a[y, x] != 0:
                continue
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                xx, yy = x + dx, y + dy
                if 0 <= xx < w and 0 <= yy < h and a[yy, xx] not in (0, 3):
                    o[y, x] = 3
                    break
    return o

PAL = {0: (170, 210, 230), 1: (240, 248, 224), 2: (110, 120, 100), 3: (16, 24, 16)}

def to_png(frames, cols, path, scale=6):
    rows = (len(frames) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * (FW + 2) * scale, rows * (FH + 2) * scale), (255, 0, 255))
    for i, f in enumerate(frames):
        im = Image.new('RGB', (FW, FH))
        im.putdata([PAL[v] for v in f.ravel()])
        im = im.resize((FW * scale, FH * scale), Image.NEAREST)
        sheet.paste(im, ((i % cols) * (FW + 2) * scale, (i // cols) * (FH + 2) * scale))
    sheet.save(path)

if __name__ == '__main__':
    fr = []
    for p in (-2, 0, 2):
        fr.append(render(pitch=math.radians(p * 5), gear=True))
    N=12
    for i in range(N):
        t = i / N
        e = 0.5 - 0.5*math.cos(math.pi*t)
        fr.append(render(yaw=math.pi * e, roll=math.radians(80) * math.sin(math.pi * t), elev=math.radians(30)*math.sin(math.pi*t)))
    to_png(fr, 6, '/home/claude/pocketpilot/preview_plane.png')
