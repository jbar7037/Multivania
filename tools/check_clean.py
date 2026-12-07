#!/usr/bin/env python3
# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
"""Checks that the files you're about to publish contain nothing from the game.

    python3 tools/check_clean.py rom/cv.nes

Looks at every file git would commit (git ls-files, plus untracked files that aren't
ignored) and fails if any of them:
  - is a ROM, patch or build product (by type),
  - contains 16 bytes in a row that also appear in the ROM (raw binary data),
  - lists 12 numbers in a row that also appear in the ROM (a byte table pasted into source),
  - contains 16+ characters of the game's text (in its own letter encoding or in ASCII).
Low-variety runs (zeros, padding, rows of dashes) and plain counts (36, 37, 38...) are skipped, so the hardware's own constants and
ordinary code don't trip it.
"""
import os, re, subprocess, sys

if len(sys.argv) < 2:
    sys.exit(__doc__)
rom = open(sys.argv[1], 'rb').read()[16:]
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(root)

def windows(data, n):
    s = set()
    for i in range(len(data) - n + 1):
        w = data[i:i + n]
        if len(set(w)) >= 6:
            s.add(bytes(w))
    return s

W16, W12 = windows(rom, 16), windows(rom, 12)

# the game's text: letters are tiles $E5-$FE, space $00
def rom_text():
    out, cur = [], []
    for b in rom:
        if 0xE5 <= b <= 0xFE: cur.append(chr(65 + b - 0xE5))
        elif b == 0 and cur: cur.append(' ')
        else:
            t = ''.join(cur).strip()
            if len(t) >= 16: out.append(t)
            cur = []
    for m in re.finditer(rb'[ -~]{16,}', rom):                 # plain ASCII text, if any
        out.append(m.group().decode())
    return out
TEXTS = rom_text()

BAD_EXT = ('.nes', '.fds', '.ips', '.bps', '.ups', '.xdelta', '.state', '.app', '.exe', '.dll', '.o', '.ppm', '.raw')

def files():
    try:
        a = subprocess.run(['git', 'ls-files', '--cached', '--others', '--exclude-standard'], capture_output=True, text=True, check=True).stdout.split('\n')
        return [f for f in a if f and os.path.isfile(f)]
    except Exception:
        sys.exit('run this inside the git repository (git init first)')

problems = 0
for f in files():
    data = open(f, 'rb').read()
    why = []
    if f.lower().endswith(BAD_EXT) or f.startswith(('gen/', 'build/', 'dist/', 'test/')) or (f.startswith('rom/') and f != 'rom/README.md'):
        why.append('a ROM, patch, generated file or build product')
    for i in range(0, max(0, len(data) - 15)):
        if data[i:i + 16] in W16:
            why.append('16+ bytes of ROM data at offset %d' % i); break
    if not why and (f.endswith(('.c', '.h', '.m', '.py', '.txt', '.md', '.sh', '.ini', '.json'))):
        text = data.decode('utf-8', 'replace')
        nums = [int(m.group(), 16) if m.group()[:2] in ('0x', '0X') else int(m.group()) for m in re.finditer(r'\b(?:0x[0-9A-Fa-f]+|\d+)\b', text)]
        for i in range(len(nums) - 11):
            w = nums[i:i + 12]
            steps = {w[j + 1] - w[j] for j in range(11)}
            if all(0 <= v < 256 for v in w) and len(steps) > 1 and bytes(w) in W12:   # not a plain count (36, 37, 38...)
                why.append('a table of 12+ values that also appears in the ROM'); break
        up = text.upper()
        for t in TEXTS:
            for k in range(0, len(t) - 15):
                chunk = t[k:k + 16]
                if chunk.strip() == chunk and len(set(chunk)) >= 6 and chunk in up:
                    why.append('the game\'s text: "%s"' % chunk); break
            if len(why) > 0 and why[-1].startswith('the game'): break
    if why:
        problems += 1
        print('NOT OK  %s: %s' % (f, '; '.join(why)))
print('%d file(s) checked, %d problem(s)' % (len(files()), problems))
sys.exit(1 if problems else 0)
