# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
import sys
sys.argv=[sys.argv[0], sys.argv[1], '/dev/null'] + sys.argv[2:]
src=open('tools/recomp.py').read().split('# ---------------------------------------------------------------- discovery')[0]
exec(src)
def dis(region, a, n):
    for _ in range(n):
        d=decode(region,a)
        if d is None: print('%04X: db %02X'%(a, byte(region,a))); a+=1; continue
        m,mode,L,ops=d
        w = ops[0]|ops[1]<<8 if L==3 else (ops[0] if L==2 else None)
        fmt={'imp':'','acc':'A','imm':'#$%02X','zp':'$%02X','zpx':'$%02X,X','zpy':'$%02X,Y','abs':'$%04X','absx':'$%04X,X','absy':'$%04X,Y','ind':'($%04X)','indx':'($%02X,X)','indy':'($%02X),Y','rel':'$%04X'}[mode]
        if mode=='rel': w=target_of(m,mode,a,ops)
        print('%04X: %s %s'%(a,m,(fmt%w) if '%' in fmt else fmt))
        a+=L
import builtins
r = sys.argv[3]; a=int(sys.argv[4],16); n=int(sys.argv[5])
dis(FIX if r=='F' else int(r), a, n)
