"""Tiny 3D renderer that turns low-poly airliners into 4-colour Game Boy sprite frames.

Colour indices in the output frames:
  0 = transparent, 1 = white, 2 = dark grey, 3 = black

Aircraft (KINDS): b737, b747, a380, concorde.  Units are sprite pixels, x = nose
direction, y = up, z = right wing.
"""
import math
import numpy as np
from PIL import Image, ImageDraw

FW, FH = 40, 32          # frame size in pixels (5x2 sprites of 8x16)
SS = 8                   # supersampling factor
KINDS = ['b737', 'b747', 'a380', 'concorde']

# ------------------------------------------------------------ helpers ------
def ring(x, cy, r, n=12, sz=1.0, sy=1.0):
    return [(x, cy + r * sy * math.cos(2 * math.pi * i / n), r * sz * math.sin(2 * math.pi * i / n))
            for i in range(n)]

def tube(faces, prof, mat='body', n=12, sz=1.0, sy=1.0, xform=None):
    rings = [ring(x, cy, r, n, sz, sy) for x, cy, r in prof]
    if xform:
        rings = [[xform(p) for p in rg] for rg in rings]
    for a, b in zip(rings, rings[1:]):
        for i in range(n):
            j = (i + 1) % n
            faces.append(([a[i], a[j], b[j], b[i]], mat))

def engine(faces, ex, ey, ez, length=7.0, r=1.5):
    """jet engine pod, intake at the front (x = ex)."""
    prof = [(ex - length, ey, r * 0.6), (ex - length + 1.0, ey, r * 0.97), (ex - 1.0, ey, r), (ex, ey, r * 0.93)]
    rings = [[(p[0], p[1], p[2] + ez) for p in ring(x, cy, rr, 8)] for x, cy, rr in prof]
    for a, b in zip(rings, rings[1:]):
        for i in range(8):
            j = (i + 1) % 8
            faces.append(([a[i], a[j], b[j], b[i]], 'engine'))
    faces.append((list(reversed(rings[-1])), 'intake'))

def pylon(faces, ex, ey, ez, wing_y):
    faces.append(([(ex - 2.0, wing_y, ez), (ex - 5.5, wing_y, ez), (ex - 5.0, ey + 0.8, ez), (ex - 1.5, ey + 0.8, ez)], 'wing'))

def leg(faces, x, y0, y1, z, wheel_r, w=1.0):
    faces.append(([(x - w / 2, y0, z), (x + w / 2, y0, z), (x + w / 2, y1, z), (x - w / 2, y1, z)], 'strut'))
    wc = y1 - wheel_r * 0.3
    faces.append(([(x + wheel_r * math.sin(2 * math.pi * i / 8), wc + wheel_r * math.cos(2 * math.pi * i / 8), z)
                   for i in range(8)], 'tire'))

def wings(faces, root_le, root_te, tip_le, tip_te, y_root, y_tip, root_z=1.5, tip_z=14.0):
    for s in (1, -1):
        faces.append(([(root_le, y_root, root_z * s), (tip_le, y_tip, tip_z * s),
                       (tip_te, y_tip, tip_z * s), (root_te, y_root, root_z * s)], 'wing'))

def stabs(faces, x_root_le, x_root_te, x_tip_le, x_tip_te, y, span):
    for s in (1, -1):
        faces.append(([(x_root_le, y, 0.5 * s), (x_tip_le, y + 0.6, span * s),
                       (x_tip_te, y + 0.6, span * s), (x_root_te, y, 0.5 * s)], 'wing'))

def fin(faces, base_le, base_te, top_le, top_te, y_base, y_top):
    faces.append(([(base_le, y_base, 0), (top_le, y_top, 0), (top_te, y_top, 0), (base_te, y_base, 0)], 'fin'))

# ------------------------------------------------------------ models -------
def model_b737(gear):
    f = []
    tube(f, [(-16.5, 2.6, 0.4), (-15.0, 2.2, 1.3), (-12.0, 1.3, 2.2), (-8.0, 0.3, 2.7), (-4.0, 0.0, 2.9),
             (8.0, 0.0, 2.9), (11.5, -0.1, 2.75), (13.5, -0.3, 2.3), (15.0, -0.6, 1.6), (16.2, -0.9, 0.8),
             (16.8, -1.1, 0.1)])
    wings(f, 4.0, -4.5, -4.0, -7.0, -1.8, -0.6)
    for s in (1, -1):
        engine(f, 5.5, -3.6, 5.8 * s)
        pylon(f, 5.5, -3.6, 5.8 * s, -2.2)
    stabs(f, -12.5, -16.0, -16.0, -17.6, 1.8, 6.5)
    fin(f, -9.5, -16.6, -15.2, -17.4, 2.4, 10.0)
    if gear:
        for s in (1, -1):
            leg(f, -2.7, -2.0, -7.0, 2.6 * s, 1.5)
        leg(f, 12.6, -2.2, -7.0, 0, 1.3, 0.9)
    win = [((x, 0.9, 2.7 * s), 'win') for x in np.arange(-9.0, 11.0, 2.0) for s in (1, -1)]
    win += [((14.0, 0.3, 1.9 * s), 'cock') for s in (1, -1)] + [((14.8, 0.1, 1.5 * s), 'cock') for s in (1, -1)]
    return f, win

def model_b747(gear):
    f = []
    tube(f, [(-17.5, 2.6, 0.4), (-16.0, 2.1, 1.4), (-12.5, 1.1, 2.3), (-8.0, 0.2, 2.75), (-4.0, 0.0, 2.85),
             (9.0, 0.0, 2.85), (12.5, -0.1, 2.7), (14.5, -0.4, 2.3), (16.0, -0.8, 1.6), (17.1, -1.1, 0.8),
             (17.6, -1.3, 0.1)])
    # the famous hump (upper deck)
    tube(f, [(0.5, 1.8, 0.2), (1.5, 2.3, 1.2), (3.0, 2.6, 1.9), (10.5, 2.6, 1.95), (13.0, 2.1, 1.8),
             (14.8, 1.2, 1.3), (16.0, 0.2, 0.6)], sz=0.8)
    wings(f, 5.0, -5.0, -6.0, -8.5, -2.0, -0.5, tip_z=14.5)
    for s in (1, -1):
        engine(f, 6.5, -3.7, 5.0 * s, 6.0, 1.35)
        pylon(f, 6.5, -3.7, 5.0 * s, -1.9)
        engine(f, 2.5, -3.0, 10.0 * s, 5.5, 1.25)
        pylon(f, 2.5, -3.0, 10.0 * s, -1.2)
    stabs(f, -13.0, -16.8, -17.0, -18.6, 1.8, 7.0)
    fin(f, -10.0, -17.4, -16.0, -18.4, 2.4, 11.6)
    if gear:
        for s in (1, -1):
            leg(f, -1.6, -2.4, -7.4, 2.4 * s, 1.5)
            leg(f, -4.4, -2.4, -7.4, 4.6 * s, 1.5)
        leg(f, 13.2, -2.4, -7.4, 0, 1.3, 0.9)
    win = [((x, 0.7, 2.8 * s), 'win') for x in np.arange(-11.0, 13.0, 2.0) for s in (1, -1)]
    win += [((x, 3.4, 1.45 * s), 'win') for x in (4.0, 6.0, 8.0, 10.0) for s in (1, -1)]
    win += [((13.6, 2.4, 1.3 * s), 'cock') for s in (1, -1)]
    return f, win

def model_a380(gear):
    f = []
    # tall double-deck oval fuselage
    tube(f, [(-17.5, 3.4, 0.4), (-16.0, 3.0, 1.4), (-12.5, 2.2, 2.6), (-8.0, 1.2, 3.4), (-4.0, 0.9, 3.75),
             (11.0, 0.9, 3.75), (13.5, 0.6, 3.3), (15.2, 0.0, 2.5), (16.6, -0.6, 1.5), (17.4, -1.0, 0.6),
             (17.8, -1.2, 0.1)], sz=0.7)
    wings(f, 5.0, -6.5, -6.0, -9.0, -2.2, -0.8, tip_z=14.5)
    for s in (1, -1):
        engine(f, 7.0, -3.9, 4.6 * s, 6.5, 1.5)
        pylon(f, 7.0, -3.9, 4.6 * s, -2.0)
        engine(f, 2.5, -3.2, 9.6 * s, 6.0, 1.4)
        pylon(f, 2.5, -3.2, 9.6 * s, -1.4)
    stabs(f, -12.5, -16.8, -16.8, -18.6, 2.2, 7.0)
    fin(f, -9.5, -17.2, -15.6, -18.4, 3.2, 11.8)
    if gear:
        for s in (1, -1):
            leg(f, -2.0, -2.6, -7.4, 2.2 * s, 1.5)
            leg(f, -4.6, -2.6, -7.4, 4.2 * s, 1.5)
        leg(f, 13.6, -2.4, -7.4, 0, 1.3, 0.9)
    win = [((x, -0.2, 2.6 * s), 'win') for x in np.arange(-11.0, 13.0, 2.0) for s in (1, -1)]
    win += [((x, 2.4, 2.2 * s), 'win') for x in np.arange(-10.0, 13.0, 2.0) for s in (1, -1)]
    win += [((15.4, 0.5, 1.4 * s), 'cock') for s in (1, -1)]
    return f, win

def model_concorde(gear):
    f = []
    # droop nose: lowered for take-off and landing (gear down)
    piv_x, piv_y, ang = 12.0, -0.3, (math.radians(-13) if gear else 0.0)
    def droop(p):
        x, y, z = p
        if x <= piv_x or ang == 0.0:
            return p
        dx, dy = x - piv_x, y - piv_y
        return (piv_x + dx * math.cos(ang) - dy * math.sin(ang), piv_y + dx * math.sin(ang) + dy * math.cos(ang), z)
    tube(f, [(-18.6, 0.9, 0.3), (-17.0, 0.6, 1.2), (-14.0, 0.2, 1.8), (-10.0, 0.0, 1.95), (8.0, 0.0, 1.95),
             (11.0, -0.1, 1.75), (13.5, -0.25, 1.35), (15.5, -0.45, 0.9), (17.4, -0.65, 0.45),
             (19.0, -0.85, 0.1)], xform=droop)
    # ogival delta wing
    for s in (1, -1):
        f.append(([(6.5, -1.3, 1.2 * s), (0.0, -1.25, 3.6 * s), (-7.0, -1.15, 6.6 * s), (-13.0, -1.05, 8.6 * s),
                   (-17.2, -1.0, 9.0 * s), (-17.2, -1.3, 1.2 * s)], 'wing'))
        # paired engine nacelles under the wing (a flat box)
        z0, z1 = 2.4 * s, 6.0 * s
        x0, x1, y0, y1 = -18.0, -8.5, -1.3, -2.7
        f.append(([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], 'engine'))      # bottom
        f.append(([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], 'engine'))      # outer side
        f.append(([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)], 'engine'))      # inner side
        f.append(([(x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (x1, y1, z0)], 'intake'))      # intake
    fin(f, -10.5, -18.2, -16.2, -18.8, 1.6, 9.2)
    if gear:
        for s in (1, -1):
            leg(f, -6.2, -1.5, -7.0, 2.8 * s, 1.3)
        leg(f, 9.5, -1.5, -6.9, 0, 1.1, 0.8)
    win = [(droop((x, 0.5, 1.85 * s)), 'win') for x in np.arange(-11.0, 11.0, 2.0) for s in (1, -1)]
    win += [(droop((14.0, 0.15, 1.15 * s)), 'cock') for s in (1, -1)]
    return f, win

SCALE = {'b737': 1.0, 'b747': 1.0, 'a380': 1.0, 'concorde': 0.93}
MODELS = {'b737': model_b737, 'b747': model_b747, 'a380': model_a380, 'concorde': model_concorde}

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

def render(pitch=0.0, yaw=0.0, roll=0.0, gear=False, elev=0.0, cx=20.0, cy=15.5, windows=True, kind='b737'):
    R = rot_matrix(pitch, yaw, roll, elev)
    faces, wins = MODELS[kind](gear)
    drawn = []
    for pts, mat in faces:
        P = (np.array(pts) * SCALE[kind]) @ R.T
        nrm = np.cross(P[1] - P[0], P[2] - P[0])
        ln = np.linalg.norm(nrm)
        nrm = nrm / ln if ln > 1e-9 else np.array([0, 0, 1.0])
        drawn.append((P[:, 2].mean(), P, nrm, mat))
    drawn.sort(key=lambda t: t[0])
    img = Image.new('P', (FW * SS, FH * SS), 0)
    d = ImageDraw.Draw(img)
    for depth, P, nrm, mat in drawn:
        n = nrm if nrm[2] >= 0 else -nrm          # two sided lighting
        lit = float(np.dot(n, LIGHT))
        if mat == 'body':
            c = 1 if lit > 0.05 else 2
        elif mat == 'wing':
            c = 1 if lit > 0.35 else 2
        elif mat == 'fin':
            c = 1 if kind == 'concorde' and lit > 0.0 else 2
        elif mat == 'engine':
            c = 1 if lit > 0.45 else 2
        elif mat in ('intake', 'strut', 'tire'):
            c = 3
        else:
            c = 2
        d.polygon([((cx + p[0]) * SS, (cy - p[1]) * SS) for p in P], fill=c)
    small = downsample(np.array(img))
    if windows:
        for p, wk in wins:
            q = (np.array(p) * SCALE[kind]) @ R.T
            side = np.array([0, 0, 1.0 if p[2] > 0 else -1.0]) @ R.T
            if side[2] < 0.55:
                continue
            x = int(round(cx + q[0] - 0.5)); y = int(round(cy - q[1] - 0.5))
            if 0 <= x < FW and 0 <= y < FH and small[y, x] != 0:
                small[y, x] = 3 if wk == 'cock' else 2
    return outline(small)

def downsample(big):
    out = np.zeros((FH, FW), np.uint8)
    for y in range(FH):
        for x in range(FW):
            blk = big[y * SS:(y + 1) * SS, x * SS:(x + 1) * SS].ravel()
            if np.count_nonzero(blk) < SS * SS * 0.42:
                continue
            vals = np.bincount(blk[blk > 0], minlength=4)
            if vals[3] >= SS * SS * 0.25:      # thin black details win early (gear, intakes)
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
    for k in KINDS:
        fr += [render(kind=k), render(kind=k, gear=True), render(kind=k, pitch=math.radians(20)),
               render(kind=k, roll=math.pi / 2), render(kind=k, yaw=1.0, roll=1.0, elev=0.4)]
    to_png(fr, 5, 'preview/models.png', scale=5)
