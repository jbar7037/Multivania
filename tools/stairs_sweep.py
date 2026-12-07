#!/usr/bin/env python3
# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
"""Stairs / room-change sweep with player 1 out of lives (development test).

    python3 tools/stairs_sweep.py [first_stage last_stage [seeds [frames]]]

For each stage (0-17, via the stage loader): two-player game, player 2 joins, player 1 loses
his last life at once, and player 2 is a stair-seeking bot (explores, tries every staircase, climbs it all the way; his
health is kept full so enemies don't end the run). Every area change is checked:
  - player 2 is alive afterwards and on screen,
  - the game did not go back to a checkpoint (no restart),
  - player 1 is still out, unless the stage number changed (a new section: he comes back),
  - nothing froze.
Needs build/cv_headless and rom/cv.nes.
"""
import os, random, re, subprocess, sys

first, last = (int(sys.argv[1]), int(sys.argv[2])) if len(sys.argv) > 2 else (0, 17)
seeds = int(sys.argv[3]) if len(sys.argv) > 3 else 4
frames = int(sys.argv[4]) if len(sys.argv) > 4 else 8000
os.makedirs('test/sweep', exist_ok=True)

def script(seed):
    r = random.Random(seed); L = ['0 0', '400 8', '405 0']; f = 1070
    pool = [0x80, 0x40, 0x10, 0x20, 0x90, 0x50, 0xA0, 0x60, 0x80, 0x40, 0x10, 0x20, 0x81, 0x41, 0x02]
    while f < frames:
        L.append(f'{f} {r.choice(pool):x}'); f += r.randint(15, 90)
    return '\n'.join(L) + '\n'

total_changes = 0; problems = []; deaths = [0]
for st in range(first, last + 1):
    stage_changes = 0
    for sd in range(1, seeds + 1):
        path = f'test/sweep/s{st}_{sd}.txt'
        open(path, 'w').write(script(st * 100 + sd))
        env = dict(os.environ, CV_START=str(st), CV_P1IDLE='600', CV_P2JOIN='1000', CV_BOT2=str(st * 100 + sd),
                   CV_KILL='1060', CV_KILL2='99999', CV_LAST='1', CV_GOD2='1',
                   CV_RULES='1', CV_FRZ='1', CV_MODELOG='1', CV_XP='1')
        out = subprocess.run(['./build/cv_headless', 'rom/cv.nes', str(frames), path, 'test/sweep', '60000', '0'],
                             env=env, capture_output=True, text=True, timeout=600).stdout.splitlines()
        R = {}; F = {}; M = []; frz = []
        for l in out:
            m = re.match(r'R(\d+) (.*)', l)
            if m: R[int(m.group(1))] = dict(re.findall(r'(\w+)=([0-9A-F/]+)', m.group(2)))
            m = re.match(r'F(\d+) P1hp.*P2 x=(\d+) y=(\d+).*p2st=([0-9A-F]+)', l)
            if m: F[int(m.group(1))] = (int(m.group(2)), int(m.group(3)), m.group(4))
            m = re.match(r'M(\d+) mode=([0-9A-F]+)/([0-9A-F]+) stage=([0-9A-F]+) area=([0-9A-F]+)', l)
            if m: M.append((int(m.group(1)), m.group(2), m.group(3), int(m.group(4), 16), int(m.group(5), 16)))
            if 'FREEZE' in l or 'STALL' in l: frz.append(l.strip())
        for l in frz[:2]: problems.append(f'stage {st} seed {sd}: {l}')
        def r_at(f):
            ks = [k for k in R if k >= f]
            return R[min(ks)] if ks else None
        prev = None; last_change = -10**9; restart_at = -10**9
        for (f, m18, m19, s28, s46) in M:
            if f < 1100: prev = (s28, s46); continue
            if m18 == '06':
                restart_at = f
                # did player 2 fall (state 07) on the way down? then it's a fall, not a stairs problem
                fell = any(F[k][2] == '07' for k in F if f - 240 <= k <= f)
                if f - last_change < 300 and not fell:
                    problems.append(f'stage {st} seed {sd}: player 2 died {f - last_change} frames after an area change (frame {last_change}) and everyone went back to the checkpoint')
                else: deaths[0] += 1                          # a fall or similar, nothing to do with stairs
            if prev and (s28, s46) != prev and m18 == '05' and f - restart_at > 5:
                stage_changes += 1; last_change = f
                after = r_at(f + 150)
                pos = F.get(min([k for k in F if k >= f + 150], default=f), None)
                what = f'stage {st} seed {sd}: area {prev} -> {(s28, s46)} at frame {f}'
                fell_after = any(F[k][2] == '07' for k in F if f < k <= f + 150)
                restart_after = any(m[0] > f and m[0] <= f + 160 and m[1] == '06' for m in M)
                if after is None or fell_after or restart_after: pass      # the bot fell off something: not about the stairs
                elif after.get('P2dead') != '0' and not any(F[k][2] == '07' for k in F if f < k <= f + 150):
                    problems.append(what + ': player 2 is down afterwards')
                else:
                    p1_back = after.get('60BB') == '0' and after.get('P1hp') not in (None, '0')
                    before = r_at(f - 60) or {}
                    p1_was_out = before.get('60BB') != '0' and before.get('lives') == '1'
                    if s28 == prev[0] and p1_back and p1_was_out: problems.append(what + ': player 1 came back (same section)')
                    if s28 != prev[0] and not p1_back: problems.append(what + ': player 1 not back in the new section')
                    if pos and not (0 < pos[1] < 240): problems.append(what + f': player 2 off screen (y={pos[1]})')
            prev = (s28, s46)
    print(f'stage {st:2d} (level {st // 3 + 1}-{st % 3 + 1}): {stage_changes} area changes tested', flush=True)
    total_changes += stage_changes
print(f'\n{total_changes} area changes tested, {deaths[0]} unrelated deaths (falls etc.), {len(problems)} problem(s)')
for p in problems: print('  ' + p)
sys.exit(1 if problems else 0)
