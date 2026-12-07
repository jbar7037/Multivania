# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
import sys, numpy as np
from nes_py import NESEnv
from PIL import Image
rom, frames, script, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
ev=[]; shots=set()
for l in open(script):
    p=l.split()
    if p[0]=='shot': shots.add(int(p[1]))
    else: ev.append((int(p[0]), int(p[1],16)))
env = NESEnv(rom)
env.reset()
cur=0; i=0
for f in range(frames):
    while i<len(ev) and ev[i][0]<=f: cur=ev[i][1]; i+=1
    obs,_,_,_,_ = env.step(cur)
    if f % 500 == 499: open(f"{out}/ram{f:05d}.bin","wb").write(bytes(env.ram))
    if f in shots: Image.fromarray(obs).save(f"{out}/r{f:05d}.png")
