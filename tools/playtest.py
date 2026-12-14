#!/usr/bin/env python3
"""Scripted play-test of the ROM in PyBoy (headless). Writes screenshots + logs state."""
import sys, os, struct
from pyboy import PyBoy
from PIL import Image

ROM = sys.argv[1] if len(sys.argv) > 1 else 'build/pocketpilot.gb'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'shots'
os.makedirs(OUT, exist_ok=True)

pb = PyBoy(ROM, window='null', sound_emulated=('SOUND' in os.environ))
pb.set_emulation_speed(0)

syms = {}
for line in open(ROM.replace('.gb', '.sym')):
    p = line.split()
    if len(p) == 2 and ':' in p[0]:
        b, a = p[0].split(':')
        syms[p[1]] = int(a, 16)

def rd(name, size=1, signed=False):
    a = syms[name]
    b = bytes(pb.memory[a + i] for i in range(size))
    fmt = {1: 'b', 2: 'h', 4: 'i'}[size] if signed else {1: 'B', 2: 'H', 4: 'I'}[size]
    return struct.unpack('<' + fmt, b)[0]

def state():
    return dict(px=rd('_px', 4, True) / 4096, alt=rd('_palt', 4, True) / 4096, spd=rd('_speed', 2, True) / 4096,
                pitch=rd('_pitch', 1, True), thr=rd('_throttle'), gear=rd('_gear'), gnd=rd('_on_ground'),
                anim=rd('_anim'), dir=rd('_dir', 1, True), st=rd('_state'), crash=rd('_crash_t'))

held = set()
def hold(btns, frames, log_every=0, tag=''):
    for b in btns:
        if b not in held:
            pb.button_press(b); held.add(b)
    for b in list(held):
        if b not in btns:
            pb.button_release(b); held.discard(b)
    for i in range(frames):
        pb.tick(1, True)
        if log_every and i % log_every == 0:
            print(tag, pb.frame_count, state())

def tap(b, wait=4):
    hold([b], 2)
    hold([], wait)

shot_n = [0]
shots = []
def shot(name):
    im = pb.screen.image.convert('RGB')
    path = os.path.join(OUT, f'{shot_n[0]:02d}_{name}.png')
    im.resize((320, 288), Image.NEAREST).save(path)
    shots.append((name, im.copy()))
    shot_n[0] += 1
    print('SHOT', name, state())

def contact(path, cols=4):
    rows = (len(shots) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * 166, rows * 160), (255, 0, 255))
    from PIL import ImageDraw
    d = ImageDraw.Draw(sheet)
    for i, (n, im) in enumerate(shots):
        x, y = (i % cols) * 166, (i // cols) * 160
        sheet.paste(im, (x, y))
        d.text((x + 2, y + 146), n[:26], fill=(255, 0, 0))
    sheet = sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST)
    sheet.save(path)

script = sys.argv[3] if len(sys.argv) > 3 else 'basic'
exec(open(os.path.join(os.path.dirname(__file__), f'pt_{script}.py')).read())
if shots: contact(os.path.join(OUT, 'contact.png'))
