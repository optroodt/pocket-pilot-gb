# 1) belly landing: take off, raise gear, come back down
hold([], 320); tap('start', 20); tap('a', 30)
hold(['a'], 100); hold(['up'], 30); hold([], 60); tap('select', 4); shot('gear_up_msg')
hold(['a'], 30)
hold(['down'], 60, 20, 'dive'); shot('warn')
for i in range(400):
    if state()['crash']: break
    hold(['down'] if state()['pitch'] > -2 else [], 1)
shot('crash0'); hold([], 12); shot('crash1'); hold([], 30); shot('crash2'); hold([], 40); shot('crash3')
hold([], 120); shot('result_belly')
# 2) try again -> nose dive
tap('a', 30); shot('retry_runway')
hold(['a'], 100); hold(['up'], 40); hold([], 140)
for i in range(600):
    s = state()
    if s['crash'] or s['st'] != 2: break
    hold(['down', 'a'], 1)
shot('dive_crash'); hold([], 160); shot('result_dive')
tap('b', 30); shot('menu_again')
# pause test
tap('a', 30); hold(['a'], 40); tap('start', 10); shot('paused'); tap('start', 10); shot('unpaused')
