# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
import random, subprocess, sys, re, os
# random 4-player sessions; P3/P4 get independent random input; flag anomalies
def script(seed, n):
    r = random.Random(seed); L = ["0 0", "400 8", "405 0"]; f = 700
    while f < n:
        x = r.random()
        b = 0x80 if x < .45 else 0x81 if x < .55 else 0x82 if x < .7 else 0x90 if x < .78 else 0x10 if x < .84 else 0x20 if x < .88 else 0x40 if x < .94 else 0x12
        L.append(f"{f} {b:x}"); f += r.randint(5, 40)
    return "\n".join(L) + "\n"
seeds = range(int(sys.argv[1]), int(sys.argv[2]))
for sd in seeds:
    open('/tmp/fz.txt', 'w').write(script(sd, 20000))
    env = dict(os.environ, CV_PAD2='1', CV_P3='1', CV_P4='1', CV_XP='1', CV_POSE='1')
    p = subprocess.run(['./build/cv_headless', 'rom/cv.nes', '20000', '/tmp/fz.txt', 'test/fzo', '60000', '0'], env=env, capture_output=True, text=True)
    stuck = 0; run = 0; last = None; far = 0; maxrun = 0
    for l in p.stdout.splitlines():
        if l.startswith('P '):
            d = dict(re.findall(r'(\w+)=([0-9A-F]+)', l))
            k = (d['st'], d['x0'], d['y0'])
            run = run + 1 if (k == last and d['st'] == '04') else 0
            maxrun = max(maxrun, run); last = k
        m = re.match(r'F\d+ P[34] dead=0 .* x=(\d+) y=(\d+)', l)
        if m and (int(m[2]) > 250 or int(m[2]) < 20): far += 1
    fails = re.findall(r'CALL FAILURES: (\d+)', p.stderr)
    print(f"seed {sd}: rc={p.returncode} call_failures={fails[0] if fails else 0} p1_stairs_frozen_max={maxrun} p34_offscreen_frames={far}", flush=True)
