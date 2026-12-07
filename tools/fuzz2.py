# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
import random, subprocess, os, re, sys
def script(seed, n):
    r = random.Random(seed); L = ["0 0", "400 8", "405 0"]; f = 700
    while f < n:
        x = r.random()
        b = 0x80 if x < .45 else 0x81 if x < .55 else 0x82 if x < .7 else 0x90 if x < .78 else 0x10 if x < .84 else 0x20 if x < .88 else 0x40 if x < .94 else 0x12
        L.append(f"{f} {b:x}"); f += r.randint(5, 40)
    for s in range(2000, n, 2000): L.append(f"shot {s}")
    return "\n".join(L) + "\n"
for sd in range(int(sys.argv[1]), int(sys.argv[2])):
    open('/tmp/fz.txt','w').write(script(sd, 25000))
    d=f'test/fz/{sd}'; os.makedirs(d, exist_ok=True)
    env = dict(os.environ, CV_PAD2='1', CV_P2JOIN='990', CV_XRAND=str(sd), CV_POSE='1', CV_SCR='1')
    p = subprocess.run(['./build/cv_headless','rom/cv.nes','25000','/tmp/fz.txt',d,'60000','0'], env=env, capture_output=True, text=True, timeout=900)
    fails = re.findall(r'CALL FAILURES: (\d+)', p.stderr); pushes = re.findall(r'scroll moves: (\d+)', p.stderr)
    wraps = 0; prev = None; rooms=set(); bad=[]
    S = {}
    for l in p.stdout.splitlines():
        if l.startswith('S'):
            q=l.split(); rooms.add((q[7],q[8])); S[int(q[0][1:])]=q
        if l.startswith('P '):
            q = dict(re.findall(r'(\w+)=([0-9A-F]+)', l)); fr=int(l.split()[1])
            x = int(q['x0'], 16)
            if prev and prev[0]=='04' and q['st']=='04' and abs(x-prev[1]) > 100: wraps += 1; bad.append(fr)
            prev = (q['st'], x)
    print(f"seed {sd}: rc={p.returncode} fails={fails[0] if fails else 0} pushes={pushes[0] if pushes else 0} p1_stair_wraps={wraps}{' at '+str(bad[:3]) if bad else ''} rooms={sorted(rooms)}", flush=True)
