/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
/* Shared CPU state and helpers for Multivania, the recompiled port. */
#ifndef CV_CPU_H
#define CV_CPU_H
#include <stdint.h>

extern uint8_t A, X, Y, S, fC, fZ, fN, fV, fI, fD;
extern uint16_t pc;
extern uint64_t cyc, evt;
extern uint8_t ram[0x800];
extern uint8_t *prg_fixed, *prg_bank;
extern int bank;
extern int frame_done;

uint8_t io_read(uint16_t a);
void io_write(uint16_t a, uint8_t v);
int cpu_service(void);
void interp_step(void);

#ifdef CV_TRACE_RD
void trace_rd(uint16_t a);
#define TRACE_RD(a) trace_rd(a)
#else
#define TRACE_RD(a)
#endif
static inline uint8_t rd(uint16_t a) {
    TRACE_RD(a);
    if (a < 0x2000) return ram[a & 0x7FF];
    if (a >= 0xC000) return prg_fixed[a - 0xC000];
    if (a >= 0x8000) return prg_bank[a - 0x8000];
    return io_read(a);
}
static inline void wr(uint16_t a, uint8_t v) {
    if (a < 0x2000) ram[a & 0x7FF] = v; else io_write(a, v);
}

#define SETNZ(v) do { uint8_t _t = (uint8_t)(v); fZ = !_t; fN = _t & 0x80; } while (0)
#define PUSH(v) (ram[0x100 | S--] = (uint8_t)(v))
#define POP() (ram[0x100 | ++S])
#define GETP(b) (uint8_t)((fN ? 0x80 : 0) | (fV ? 0x40 : 0) | 0x20 | ((b) ? 0x10 : 0) | \
                          (fD ? 8 : 0) | (fI ? 4 : 0) | (fZ ? 2 : 0) | (fC ? 1 : 0))
#define SETP(p) do { uint8_t _p = (p); fN = _p & 0x80; fV = (_p >> 6) & 1; fD = (_p >> 3) & 1; \
                     fI = (_p >> 2) & 1; fZ = (_p >> 1) & 1; fC = _p & 1; } while (0)

static inline void op_adc(uint8_t m) {
    unsigned s = A + m + fC;
    fV = ((~(A ^ m) & (A ^ s)) & 0x80) != 0;
    fC = s > 0xFF; A = (uint8_t)s; SETNZ(A);
}
static inline void op_cmp(uint8_t r, uint8_t m) { fC = r >= m; SETNZ((uint8_t)(r - m)); }
static inline void op_bit(uint8_t m) { fZ = !(A & m); fN = m & 0x80; fV = (m >> 6) & 1; }
static inline uint8_t op_asl(uint8_t v) { fC = v >> 7; v <<= 1; SETNZ(v); return v; }
static inline uint8_t op_lsr(uint8_t v) { fC = v & 1; v >>= 1; SETNZ(v); return v; }
static inline uint8_t op_rol(uint8_t v) { uint8_t c = fC; fC = v >> 7; v = (uint8_t)((v << 1) | c); SETNZ(v); return v; }
static inline uint8_t op_ror(uint8_t v) { uint8_t c = fC; fC = v & 1; v = (uint8_t)((v >> 1) | (c << 7)); SETNZ(v); return v; }
static inline uint8_t op_inc(uint8_t v) { v++; SETNZ(v); return v; }
static inline uint8_t op_dec(uint8_t v) { v--; SETNZ(v); return v; }

#endif
