# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
import sys
T=sys.argv[2]; sys.argv=[sys.argv[0], sys.argv[1], '/dev/null']
src=open('tools/recomp.py').read().split('# ---------------------------------------------------------------- code generation')[0]
exec(src)
targets = [int(x,16) for x in T.split(',')]
for region in [FIX]+LIVE:
    for a,(m,mode,L,ops) in sorted(found[region].items()):
        if L==1: continue
        v = ops[0] if L==2 else ops[0]|ops[1]<<8
        if mode in ('zp','zpx','zpy','abs','absx','absy','indx','indy') and v in targets:
            print(region, '%04X'%a, m, mode, '%04X'%v)
