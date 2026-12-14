# capture every frame across the end of a bank turn, both directions
hold([], 320); tap('start', 20); tap('a', 30)
hold(['a'], 100); hold(['up'], 30); hold([], 120); tap('select', 4); hold([], 30)
import numpy as np
def facing():
    # nose side = side where the fuselage is lower/longer... use tail fin: darkest column mass in top half of plane box
    a = np.array(pb.screen.image.convert('L'))[:120]
    return a
for d in ('right', 'left'):
    tap(d, 1)
    for f in range(60):
        hold([], 1)
        if 40 <= f <= 56: shot(f'{d}{f}')
    hold([], 30)
