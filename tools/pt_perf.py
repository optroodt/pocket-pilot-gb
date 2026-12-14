hold([], 320); tap('start', 20); tap('a', 30)
hold(['a'], 110); hold(['up'], 60); hold([], 120); tap('select', 10)
hold(['up'], 20); hold([], 200)
def fps(label, n=240, btn=[]):
    f0 = rd('_frame'); e0 = pb.frame_count
    hold(btn, n)
    print(label, 'game frames per 100 emu frames:', round(((rd('_frame') - f0) % 256) * 100 / (pb.frame_count - e0), 1), state())
fps('cruise')
tap('left', 0); fps('roll', 48)
fps('cruise2')
tap('right', 0); fps('turn', 48)
fps('cruise3')
hold(['down'], 30)
fps('descend', 240)
