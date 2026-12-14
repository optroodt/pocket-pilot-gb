hold([], 320); tap('start', 20)
for i in range(3): tap('left', 4)      # FROM: AMS -> LON(skip PAR) -> MAD -> LIS
shot('menu')
tap('a', 30)
hold(['a'], 100); hold(['up'], 30); hold([], 60); tap('select', 4)
hold(['up'], 10); hold([], 60)
tap('left', 4)    # bank turn to head west
hold([], 60)
for f in range(2000):
    s = state()
    btn = []
    if s['alt'] < 60 and s['pitch'] < 2: btn.append('up')
    if s['alt'] > 80 and s['pitch'] > -1: btn.append('down')
    hold(btn, 1)
    if s['anim'] == 1 and s['px'] < 2000: shot('edge_turn'); break
hold([], 20); shot('edge_turn2'); hold([], 60); shot('after_edge')
# touchdown puff check: land back at LIS
print('END', state())
