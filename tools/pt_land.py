# Full flight AMS -> PAR with a crude scripted pilot.
hold([], 320); tap('start', 20)
for _ in range(int(os.environ.get('PLANE', '0'))): tap('right', 6)
shot('menu'); tap('a', 30)
DEST_X = (3548 + 32) * 8
phase = 'takeoff'
shots_taken = set()
def once(tag):
    if tag not in shots_taken:
        shots_taken.add(tag); shot(tag)
for f in range(6000):
    s = state()
    if s['st'] != 2:
        break
    dist = abs(s['px'] - DEST_X)
    btn = []
    if phase == 'takeoff':
        if s['thr'] < 100: btn.append('a')
        if s['spd'] > 1.0 and s['pitch'] < 3: btn.append('up')
        if not s['gnd']: once('airborne')
        if s['alt'] > 40 and s['gear']:
            btn.append('select'); phase = 'climb'
    elif phase == 'climb':
        if s['alt'] < 260:
            if s['pitch'] < 3: btn.append('up')
        else:
            if s['pitch'] > 0: btn.append('down')
            else: phase = 'cruise'
    elif phase == 'cruise':
        once('cruise')
        if s['thr'] > 70: btn.append('b')
        if dist < s['alt']*5 + 500: phase = 'descend'
    elif phase == 'descend':
        once('descend')
        if s['thr'] > 35: btn.append('b')
        want = -2 if s['alt'] > 60 else -1
        if s['alt'] < 140 and not s['gear']: btn.append('select')
        if s['pitch'] > want: btn.append('down')
        elif s['pitch'] < want: btn.append('up')
        if s['alt'] < 40: once('final')
        if s['alt'] < 14: phase = 'flare'
    elif phase == 'flare':
        once('flare')
        if s['pitch'] < 0: btn.append('up')
        if s['thr'] > 20: btn.append('b')
        if s['gnd']: phase = 'rollout'
    elif phase == 'rollout':
        once('touchdown')
        btn.append('b')
        if s['spd'] < 0.3: once('slow')
    # SELECT is edge-triggered: release after pressing
    if 'select' in btn and 'select' in held:
        btn.remove('select')
    hold(btn, 1)
    if f % 300 == 0: print(f, phase, round(dist), s)
hold([], 120); shot('result')
print('END', state())
