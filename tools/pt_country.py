# Lisbon -> Madrid, low and slow over the countryside; then head west to test the world edge
hold([], 320); tap('start', 20)
# origin: AMS(4) -> press left 4 times = LIS(0); dest PAR(3) -> right? set dest to MAD(1)
for i in range(4): tap('left', 4)
tap('down', 4)
for i in range(2): tap('left', 4)
shot('menu_lis_mad')
tap('a', 30)
hold(['a'], 100); hold(['up'], 30); hold([], 50); tap('select', 4)
for f in range(1500):
    s = state()
    btn = []
    if s['alt'] < 40 and s['pitch'] < 2: btn.append('up')
    if s['alt'] > 50 and s['pitch'] > -1: btn.append('down')
    if s['thr'] > 60: btn.append('b')
    hold(btn, 1)
    if f % 250 == 0: shot(f'country{f}')
# turn back west and fly to the edge
tap('left', 4)
hold([], 60)
for f in range(3000):
    s = state()
    btn = ['a'] if s['thr'] < 100 else []
    if s['alt'] < 60 and s['pitch'] < 2: btn.append('up')
    if s['alt'] > 80 and s['pitch'] > -1: btn.append('down')
    hold(btn, 1)
    if s['anim'] == 1: shot('edge_turn'); break
print('END', state())
hold([], 60); shot('after_edge')
