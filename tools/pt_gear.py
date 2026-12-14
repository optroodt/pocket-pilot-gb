# gear reliability: realistic taps during varied activity, plus a bouncing switch
hold([], 320); tap('start', 20); tap('a', 30)
hold(['a'], 100); hold(['up'], 30); hold([], 150)
import random
random.seed(1)
def level():
    for _ in range(600):                  # climb back up if needed
        s = state()
        if s['alt'] >= 120 or s['st'] != 2: break
        hold(['a'] + (['up'] if s['pitch'] < 2 else []), 4)
    for _ in range(50):
        s = state()
        if s['pitch'] == 0: break
        hold(['down'] if s['pitch'] > 0 else ['up'], 10); hold([], 2)
    while state()['thr'] > 70: hold(['b'], 5)
level()
miss = 0
for i in range(60):
    ctx = random.choice([[], ['up'], ['down'], ['a'], ['b']])
    if i % 10 == 3: tap('left', 0)
    if i % 10 == 7: tap('right', 0)
    g0 = state()['gear']
    hold(ctx + ['select'], random.choice([2, 3, 4])); hold(ctx, random.choice([10, 12, 15, 25]))
    if state()['gear'] == g0: miss += 1; print('MISS', i, state())
    level()
print('gear taps 60 missed', miss, 'final state', state()['st'])
wrong = 0
for i in range(20):
    g0 = state()['gear']
    hold(['select'], 2); hold([], 1); hold(['select'], 2); hold([], 30)
    if state()['gear'] == g0: wrong += 1
    level()
print('bouncy presses 20, wrong', wrong, 'final state', state()['st'])
