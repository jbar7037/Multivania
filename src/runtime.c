/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
#include <math.h>
/* Hardware runtime for the recompiled port: picture chip, sound chip,
   controllers, bank switching, interrupts, and the dispatcher that moves
   between recompiled banks. */
#include "cpu.h"
#include "nes.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- provided by the generated code ---- */
typedef void (*region_fn)(void);
extern const region_fn recomp_bank_fn[];
extern const uint8_t *const recomp_bank_map[];
extern const region_fn recomp_fixed_fn;
extern const uint8_t *const recomp_fixed_map;
extern const int recomp_nbanks;
extern const char *recomp_rom_sha1;

/* ---- CPU state ---- */
uint8_t A, X, Y, S, fC, fZ, fN, fV, fI, fD;
uint16_t pc;
uint64_t cyc, evt;
uint8_t ram[0x800];
uint8_t *prg_fixed, *prg_bank;
int bank;
int frame_done;
uint64_t nes_interp_count;

static const uint8_t *prg;
static int nbanks;
static uint8_t sram[0x2000];
static nes_config cfg = {0, 0, 48000};
uint32_t nes_framebuffer[256 * 240];

/* ---- PPU state ---- */
static uint8_t chr[0x2000], ntram[0x800], pal[32], oam[256];
static uint8_t pctrl, pmask, pstatus, oamaddr, fine_x, wlatch, rbuf, openbus;
static uint16_t v, t;
static int line, dot, vmirror;
static uint64_t dot_total;
static int nmi_pending, s0_dot = -1, split_line = -1;
/* "extra time" window: the picture chip is held at the start of vblank while the CPU keeps running */
static uint64_t stall_total, fz_start, fz_len;
static int poll_count;
/* "no slowdown": when the next frame would start while the game is still busy with the
   last one (its flag $1B is set, so its NMI would skip the frame), the picture chip waits
   at the start of vblank until the game is done. */
#define BUSY_FLAG 0x1B
#define BUSY_CAP 150000u                /* at most ~5 frames of CPU time per frame */
static int busy_hold, busy_done;
uint64_t rt_busy_max, rt_busy_frames;
int rt_busy_cap_pc, rt_busy_cap_bank, rt_busy_caps;          /* how long the longest busy frame needed (diagnostics) */
int sram_inside; uint8_t sram_p2S; uint32_t sram_stat[0x100][4];   /* [addr][in-read, in-write, out-read, out-write] */
static int in_call;   /* consecutive status reads with nothing in between: the game is waiting on the PPU */

static void end_freeze_now(void) {
    if (fz_len && cyc < fz_start + fz_len) { fz_len = cyc > fz_start ? cyc - fz_start : 0; evt = 0; }
}

/* ---- input ---- */
static uint8_t pad_state[2], pad_shift[2], pad_strobe;

/* ---- APU ---- */
typedef struct {
    uint8_t enabled, duty, halt, constvol, vol, env_start, env_div, env_decay;
    uint8_t sw_en, sw_per, sw_neg, sw_shift, sw_reload, sw_div, seq, len;
    uint16_t per, timer;
} pulse_t;
static pulse_t pu[2];
static struct { uint8_t enabled, halt, lin_reload_val, lin, lin_reload, seq, len; uint16_t per, timer; } tri;
static struct { uint8_t enabled, halt, constvol, vol, env_start, env_div, env_decay, mode, len; uint16_t per, timer, lfsr; } noi;
static struct {
    uint8_t enabled, irq_en, loop, rate, out, buf, buf_full, shift, bits, silence, irq;
    uint16_t addr, start, cur_addr, len, remain, timer, per;
} dmc;
static uint8_t fc_mode5, fc_inhibit, frame_irq;
static uint32_t fc_cyc;
static uint64_t apu_cyc;
static double samp_acc, samp_cnt, cyc_per_sample = 1789773.0 / 48000.0, rate_adj = 1.0, samp_phase;
static float hp_prev_in, hp_prev_out, lp_out;

#define RING 32768
static int16_t ring[RING];
static uint32_t ring_w, ring_r;

static const uint8_t len_table[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                      12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint8_t duty_tab[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0},
                                       {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};
static const uint8_t tri_seq[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint16_t noise_per[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const uint16_t dmc_rate[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};
static float pulse_mix[31], tnd_mix[203];

static const uint32_t nes_rgb_std[64] = {
    0x666666, 0x002A88, 0x1412A7, 0x3B00A4, 0x5C007E, 0x6E0040, 0x6C0600, 0x561D00, 0x333500, 0x0B4800, 0x005200, 0x004F08, 0x00404D, 0x000000, 0x000000, 0x000000,
    0xADADAD, 0x155FD9, 0x4240FF, 0x7527FE, 0xA01ACC, 0xB71E7B, 0xB53120, 0x994E00, 0x6B6D00, 0x388700, 0x0C9300, 0x008F32, 0x007C8D, 0x000000, 0x000000, 0x000000,
    0xFFFEFF, 0x64B0FF, 0x9290FF, 0xC676FF, 0xF36AFF, 0xFE6ECC, 0xFE8170, 0xEA9E22, 0xBCBE00, 0x88D800, 0x5CE430, 0x45E082, 0x48CDDE, 0x4F4F4F, 0x000000, 0x000000,
    0xFFFEFF, 0xC0DFFF, 0xD3D2FF, 0xE8C8FF, 0xFBC2FF, 0xFEC4EA, 0xFECCC5, 0xF7D8A5, 0xE4E594, 0xCFEF96, 0xBDF4AB, 0xB3F3CC, 0xB5EBF2, 0xB8B8B8, 0x000000, 0x000000,
};
static uint32_t nes_rgb[64];               /* the palette in use: nes_rgb_std (or a generated one) after the picture settings */

/* An NTSC composite palette, generated the way the NES's video signal is decoded
   (after Bisqwit's palette generator): 12 phase samples of the square-wave signal per
   colour, turned into YIQ and then RGB. */
static void ntsc_palette(uint32_t out[64]) {
    static const float levels[8] = {0.350f, 0.518f, 0.962f, 1.550f, 1.094f, 1.506f, 1.962f, 1.962f};
    const float black = 0.518f, white = 1.962f, hue = 4.0f, sat = 1.2f, gamma = 2.0f;    /* a little softer than the standard palette */
    for (int p = 0; p < 64; p++) {
        int color = p & 15, level = (p >> 4) & 3;
        if (color >= 14) { out[p] = 0; continue; }
        float lo = levels[level + 4 * (color == 0)], hi = levels[level + 4 * (color < 13)];
        float y = 0, i = 0, q = 0;
        for (int s = 0; s < 12; s++) {
            int in_phase = (color + s) % 12 < 6;
            float v = ((in_phase ? hi : lo) - black) / (white - black) / 12.0f;
            y += v;
            i += v * cosf(3.14159265f * (s + hue) / 6.0f) * sat;
            q += v * sinf(3.14159265f * (s + hue) / 6.0f) * sat;
        }
        float rgb[3] = { y + 0.946882f * i + 0.623557f * q, y - 0.274788f * i - 0.635691f * q, y - 1.108545f * i + 1.709007f * q };
        uint32_t c = 0;
        for (int k = 0; k < 3; k++) {
            float f = rgb[k] <= 0 ? 0 : powf(rgb[k], 2.2f / gamma);
            int v = (int)(f * 255.0f + 0.5f);
            c = c << 8 | (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        out[p] = c;
    }
}

/* Picture settings: palette 0 standard, 1 NTSC composite, 2 sepia, 3 grayscale;
   saturation and contrast in percent (100 = unchanged), brightness -50..50,
   gamma in hundredths (100 = unchanged). */
void nes_set_picture(int palette, int saturation, int brightness, int contrast, int gamma) {
    uint32_t base[64];
    if (palette == 1) ntsc_palette(base); else memcpy(base, nes_rgb_std, sizeof base);
    float s = saturation / 100.0f, k = contrast / 100.0f, g = gamma > 0 ? 100.0f / gamma : 1.0f;
    for (int i = 0; i < 64; i++) {
        float c[3] = { (float)(base[i] >> 16 & 255), (float)(base[i] >> 8 & 255), (float)(base[i] & 255) };
        float y = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
        if (palette == 2) { c[0] = y * 1.10f; c[1] = y * 0.92f; c[2] = y * 0.70f; }            /* sepia */
        else if (palette == 3) c[0] = c[1] = c[2] = y;                                         /* grayscale */
        y = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
        uint32_t out = 0;
        for (int j = 0; j < 3; j++) {
            float v = y + (c[j] - y) * s;                       /* saturation */
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            float f = v / 255.0f;                               /* contrast: an S-curve that keeps black and white */
            f = f < 0.5f ? 0.5f * powf(2 * f, k) : 1 - 0.5f * powf(2 - 2 * f, k);
            v = f * 255.0f * (1 + brightness / 100.0f);         /* brightness: scales, so black stays black */
            if (v > 255) v = 255;
            v = 255.0f * powf(v / 255.0f, g);                   /* gamma */
            int iv = (int)(v + 0.5f);
            out = out << 8 | (uint32_t)(iv < 0 ? 0 : iv > 255 ? 255 : iv);
        }
        nes_rgb[i] = out;
    }
}

/* Player colours: sprite palette entries 0x11-0x13 (player 1) and 0x15-0x17 (player 2)
   are shown as other colours while the game has its usual values in them (so the
   game's own flashes still show). */
static uint8_t spr_expect[32], spr_value[32] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};   /* 0xFF: as the game has it */
/* which sprites are players 1 and 2 (nonzero) rather than anything else: set in the OAM
   buffer by the sprite builder (extra_players.c), copied along with sprite DMA */
uint8_t rt_oam_owner_buf[64];
static uint8_t oam_owner[64];
void rt_set_sprite_colour(int index, uint8_t expect, uint8_t value) {
    spr_expect[index & 31] = expect; spr_value[index & 31] = value;
}


/* ================================================================ timing */
static uint64_t eff_now(void) {
    if (fz_len) {
        if (cyc >= fz_start + fz_len) { stall_total += fz_len; fz_len = 0; }
        else return fz_start - stall_total;
    }
    return cyc - stall_total;
}

/* ================================================================ PPU */
static inline uint16_t nt_index(uint16_t a) {
    a &= 0x0FFF;
    return vmirror ? (a & 0x07FF) : (((a >> 1) & 0x400) | (a & 0x3FF));
}
static inline uint8_t pal_index(uint16_t a) {
    a &= 0x1F;
    if ((a & 0x13) == 0x10) a &= 0x0F;
    return (uint8_t)a;
}
static uint8_t vram_read(uint16_t a) {
    a &= 0x3FFF;
    if (a < 0x2000) return chr[a];
    if (a < 0x3F00) return ntram[nt_index(a)];
    return pal[pal_index(a)];
}
static void vram_write(uint16_t a, uint8_t val) {
    a &= 0x3FFF;
    if (a < 0x2000) chr[a] = val;
    else if (a < 0x3F00) ntram[nt_index(a)] = val;
    else pal[pal_index(a)] = val & 0x3F;
}

static void inc_y(void) {
    if ((v & 0x7000) != 0x7000) { v += 0x1000; return; }
    v &= ~0x7000;
    int y = (v & 0x3E0) >> 5;
    if (y == 29) { y = 0; v ^= 0x800; }
    else if (y == 31) y = 0;
    else y++;
    v = (uint16_t)((v & ~0x3E0) | (y << 5));
}

static uint16_t hud_bgtab;
int nt_log;
/* which player each pixel of the picture belongs to (1-4, 0 = none), for outlines */
uint8_t rt_player_mask[240 * 256];
uint8_t rt_player_rows[240];                 /* lines that have any player pixel */
static void render_line(int L) {
    if (L == 24) hud_bgtab = (pctrl & 0x10) ? 0x1000 : 0;   /* pattern table the status bar is drawn with */
    uint32_t *row = nes_framebuffer + L * 256;
    uint8_t gray = (pmask & 1) ? 0x30 : 0x3F;
    if (!(pmask & 0x18)) {
        uint8_t c = ((v & 0x3F00) == 0x3F00) ? pal[pal_index(v)] : pal[0];
        uint32_t rgb = 0xFF000000u | nes_rgb[c & gray];
        for (int x = 0; x < 256; x++) row[x] = rgb;
        memset(rt_player_mask + L * 256, 0, 256);
        rt_player_rows[L] = 0;
        return;
    }
    uint8_t bgx[33 * 8 + 8];                              /* 33 tiles from the left edge of tile 0 */
    uint8_t *bg = bgx + fine_x;                            /* ... shifted by the fine scroll */
    static uint64_t spread[256];                           /* bit 7-b of a byte -> byte b */
    if (!spread[1]) for (int v = 0; v < 256; v++) { uint64_t s = 0; for (int b = 0; b < 8; b++) s |= (uint64_t)((v >> (7 - b)) & 1) << (8 * b); spread[v] = s; }
    if (!(pmask & 0x08)) memset(bgx, 0, sizeof bgx);
    if (pmask & 0x08) {
        uint16_t vv = v;
        uint16_t ptab = (pctrl & 0x10) ? 0x1000 : 0;
        int fy = (vv >> 12) & 7;
        for (int tile = 0; tile < 33; tile++) {
            uint8_t id = ntram[nt_index(0x2000 | (vv & 0x0FFF))];
            uint8_t at = ntram[nt_index(0x23C0 | (vv & 0x0C00) | ((vv >> 4) & 0x38) | ((vv >> 2) & 7))];
            uint8_t palsel = (at >> (((vv >> 4) & 4) | (vv & 2))) & 3;
            uint8_t lo = chr[ptab + id * 16 + fy], hi = chr[ptab + id * 16 + fy + 8];
            uint64_t pix = spread[lo] | spread[hi] << 1;
            pix |= ((pix | pix >> 1) & 0x0101010101010101ull) * (uint64_t)(palsel << 2);   /* palette on opaque pixels */
            memcpy(bgx + tile * 8, &pix, 8);
            if ((vv & 0x1F) == 31) { vv &= ~0x1F; vv ^= 0x400; } else vv++;
        }
        if (!(pmask & 0x02)) memset(bg, 0, 8);
    }
    /* sprites: pixel value, behind-background flag, sprite-0 flag */
    uint8_t sp[256], spbehind[256], sp0[256], spown[256], spwho[256];
    int any_sprite = 0;
    memset(sp, 0, sizeof sp); memset(sp0, 0, sizeof sp0); memset(spwho, 0, sizeof spwho);
    if ((pmask & 0x10) && L > 0) {
        int h = (pctrl & 0x20) ? 16 : 8, count = 0;
        for (int i = 0; i < 64; i++) {
            int y = oam[i * 4];
            int r = L - 1 - y;
            if (r < 0 || r >= h) continue;
            if (++count > 8) {
                pstatus |= 0x20;
                if (cfg.sprite_limit) break;
            }
            uint8_t tileid = oam[i * 4 + 1], attr = oam[i * 4 + 2];
            int sx = oam[i * 4 + 3];
            if (attr & 0x80) r = h - 1 - r;
            uint16_t addr;
            if (h == 16) {
                addr = (uint16_t)(((tileid & 1) ? 0x1000 : 0) + (tileid & 0xFE) * 16);
                if (r >= 8) { addr += 16; r -= 8; }
            } else addr = (uint16_t)(((pctrl & 0x08) ? 0x1000 : 0) + tileid * 16);
            uint8_t lo = chr[addr + r], hi = chr[addr + r + 8];
            for (int b = 0; b < 8; b++) {
                int px = sx + b;
                if (px > 255) break;
                int bit = (attr & 0x40) ? b : 7 - b;
                uint8_t c = (uint8_t)(((lo >> bit) & 1) | (((hi >> bit) & 1) << 1));
                if (!c || sp[px]) continue;
                if (px < 8 && !(pmask & 0x04)) continue;
                sp[px] = (uint8_t)(0x10 | c | ((attr & 3) << 2));
                any_sprite = 1;
                spbehind[px] = attr & 0x20;
                /* a player's sprite: player 1 is drawn in palette 0, player 2 in palette 1 (the hack
                   swaps which of them is drawn from where, so the palette says who it is) */
                spown[px] = (uint8_t)(oam_owner[i] && (attr & 3) < 2);
                spwho[px] = oam_owner[i] ? (uint8_t)((attr & 3) < 2 ? (attr & 3) + 1 : 1) : 0;
                if (i == 0) sp0[px] = 1;
            }
        }
    }
    uint32_t lut[16];                                      /* this line's background colours */
    for (int i = 0; i < 16; i++) lut[i] = 0xFF000000u | nes_rgb[pal[i & 3 ? i : 0] & gray];
    uint8_t *mask = rt_player_mask + L * 256, any_who = 0;
    if (!any_sprite) {                                     /* no sprite on this line */
        for (int x = 0; x < 256; x++) row[x] = lut[bg[x]];
        memset(mask, 0, 256);
        rt_player_rows[L] = 0;
        return;
    }
    for (int x = 0; x < 256; x++) {
        uint8_t b = bg[x], s = sp[x], c;
        if (!s) { row[x] = lut[b]; mask[x] = 0; continue; }
        if (sp0[x] && b && x < 255 && s0_dot < 0 && !(pstatus & 0x40)) s0_dot = x + 2;
        uint8_t who = 0;
        if (!b || !spbehind[x]) { c = pal[s & 0x1F]; who = spwho[x]; if (spown[x] && spr_value[s & 0x1F] != 0xFF && c == spr_expect[s & 0x1F]) c = spr_value[s & 0x1F]; }
        else c = b ? pal[b] : pal[0];
        row[x] = 0xFF000000u | nes_rgb[c & gray];
        mask[x] = who;
        any_who |= who;
    }
    rt_player_rows[L] = any_who != 0;
}

static int ppu_tick(void) {   /* one dot; returns 1 when the extra-time window starts */
    int froze = 0;
    int rendering = pmask & 0x18;
    if (line < 240) {
        if (dot == 0) render_line(line);
        if (dot == s0_dot) { pstatus |= 0x40; s0_dot = -1; split_line = line; }
        if (rendering) {
            if (dot == 256) inc_y();
            else if (dot == 257) v = (uint16_t)((v & ~0x041F) | (t & 0x041F));
        }
    } else if (line == 241 && dot == 1 && cfg.extra_cycles > 0 && !busy_done && ram[BUSY_FLAG]) {
        /* hold here (this dot runs again once the game is done) */
        fz_start = dot_total / 3 + stall_total;
        fz_len = BUSY_CAP;
        busy_hold = 1;
        return 1;
    } else if (line == 241 && dot == 1) {
        busy_done = 0;
        pstatus |= 0x80;
        if (pctrl & 0x80) nmi_pending = 1;
        frame_done = 1;
        evt = 0;
        if (cfg.extra_cycles > 0) {
            fz_start = dot_total / 3 + stall_total;
            fz_len = (uint64_t)cfg.extra_cycles;
            poll_count = 0;
            froze = 1;
        }
    } else if (line == 261) {
        if (dot == 1) { pstatus &= 0x1F; s0_dot = -1; }
        if (rendering) {
            if (dot == 256) inc_y();
            else if (dot == 257) v = (uint16_t)((v & ~0x041F) | (t & 0x041F));
            else if (dot >= 280 && dot <= 304) v = (uint16_t)((v & ~0x7BE0) | (t & 0x7BE0));
        }
    }
    dot++; dot_total++;
    if (dot == 341) { dot = 0; if (++line == 262) line = 0; }
    return froze;
}

static void apu_sync(uint64_t target);

/* The next dot on this line at which ppu_tick does anything (341 = none before the line
   ends). Dots in between only count, so ppu_sync steps over them in one go. */
static int next_event_dot(void) {
    int rendering = pmask & 0x18, n = 341;
    #define EV(d) do { if ((d) >= dot && (d) < n) n = (d); } while (0)
    if (line < 240) {
        EV(0);
        if (s0_dot >= 0) EV(s0_dot);
        if (rendering) { EV(256); EV(257); }
    } else if (line == 241) {
        EV(1);
    } else if (line == 261) {
        EV(1);
        if (rendering) { EV(256); EV(257); if (dot >= 280 && dot <= 304) n = dot; else EV(280); }
    }
    #undef EV
    return n;
}

static void ppu_sync(void) {
    uint64_t target = eff_now() * 3;
    while (dot_total < target) {
        int ev = next_event_dot();
        if (ev > dot) {                                   /* quiet dots: just count them */
            uint64_t n = (uint64_t)(ev - dot);
            if (dot_total + n > target) n = target - dot_total;
            dot += (int)n; dot_total += n;
            if (dot == 341) { dot = 0; if (++line == 262) line = 0; }
            continue;
        }
        if (ppu_tick()) break;
    }
    apu_sync(eff_now());
}

/* ================================================================ APU */
static void env_clock(uint8_t *start, uint8_t *div, uint8_t *decay, uint8_t vol, uint8_t loop) {
    if (*start) { *start = 0; *decay = 15; *div = vol; return; }
    if (*div) { (*div)--; return; }
    *div = vol;
    if (*decay) (*decay)--; else if (loop) *decay = 15;
}
static uint16_t sweep_target(int i) {
    pulse_t *p = &pu[i];
    uint16_t ch = p->per >> p->sw_shift;
    if (p->sw_neg) return (uint16_t)(p->per - ch - (i == 0));
    return (uint16_t)(p->per + ch);
}
static void quarter_frame(void) {
    for (int i = 0; i < 2; i++) env_clock(&pu[i].env_start, &pu[i].env_div, &pu[i].env_decay, pu[i].vol, pu[i].halt);
    env_clock(&noi.env_start, &noi.env_div, &noi.env_decay, noi.vol, noi.halt);
    if (tri.lin_reload) tri.lin = tri.lin_reload_val; else if (tri.lin) tri.lin--;
    if (!tri.halt) tri.lin_reload = 0;
}
static void half_frame(void) {
    for (int i = 0; i < 2; i++) {
        pulse_t *p = &pu[i];
        if (p->len && !p->halt) p->len--;
        uint16_t tg = sweep_target(i);
        if (p->sw_div == 0 && p->sw_en && p->sw_shift && p->per >= 8 && tg <= 0x7FF) p->per = tg;
        if (p->sw_div == 0 || p->sw_reload) { p->sw_div = p->sw_per; p->sw_reload = 0; }
        else p->sw_div--;
    }
    if (tri.len && !tri.halt) tri.len--;
    if (noi.len && !noi.halt) noi.len--;
}
static void dmc_fetch(void) {
    if (!dmc.buf_full && dmc.remain) {
        dmc.buf = rd(dmc.cur_addr);
        dmc.buf_full = 1;
        dmc.cur_addr = (uint16_t)(dmc.cur_addr == 0xFFFF ? 0x8000 : dmc.cur_addr + 1);
        if (--dmc.remain == 0) {
            if (dmc.loop) { dmc.cur_addr = dmc.start; dmc.remain = dmc.len; }
            else if (dmc.irq_en) dmc.irq = 1;
        }
    }
}
static inline int pulse_out(int i) {
    pulse_t *p = &pu[i];
    if (!p->len || p->per < 8 || sweep_target(i) > 0x7FF) return 0;
    if (!duty_tab[p->duty][p->seq]) return 0;
    return p->constvol ? p->vol : p->env_decay;
}
static void push_sample(float s) {
    /* DC-blocking high-pass, gentle low-pass */
    float hp = s - hp_prev_in + 0.996f * hp_prev_out;
    hp_prev_in = s; hp_prev_out = hp;
    lp_out += (hp - lp_out) * 0.6f;
    float o = lp_out * 1.6f;
    if (o > 1) o = 1; if (o < -1) o = -1;
    uint32_t w = __atomic_load_n(&ring_w, __ATOMIC_RELAXED);
    if (w - __atomic_load_n(&ring_r, __ATOMIC_ACQUIRE) < RING) {
        ring[w % RING] = (int16_t)(o * 32000);
        __atomic_store_n(&ring_w, w + 1, __ATOMIC_RELEASE);
    }
}
static int mix_dirty = 1;          /* something that feeds the mixer changed */
static float mix_cache;
static inline void mix_update(void) {
    if (mix_dirty) {
        int p = pulse_out(0) + pulse_out(1);
        int tv = tri_seq[tri.seq];
        int nv = (noi.len && !(noi.lfsr & 1)) ? (noi.constvol ? noi.vol : noi.env_decay) : 0;
        mix_cache = pulse_mix[p] + tnd_mix[3 * tv + 2 * nv + dmc.out];
        mix_dirty = 0;
    }
}
/* How many cycles from now until something happens (a frame-counter step, a channel
   timer running out, a sample being due): the cycles before it only count down. */
static uint64_t apu_quiet(uint64_t left) {
    uint64_t k = left;
    static const int thr4[] = {7457, 14913, 22371, 29829, 29830}, thr5[] = {7457, 14913, 22371, 37281, 37282};
    const int *thr = fc_mode5 ? thr5 : thr4;
    for (int i = 0; i < 5; i++) if (thr[i] > fc_cyc) { if ((uint64_t)(thr[i] - fc_cyc) < k) k = (uint64_t)(thr[i] - fc_cyc); break; }
    uint64_t first_odd = ((apu_cyc + 1) & 1) ? 1 : 2;
    for (int i = 0; i < 2; i++) { uint64_t e = first_odd + 2 * (uint64_t)pu[i].timer; if (e < k) k = e; }
    if ((uint64_t)tri.timer + 1 < k) k = (uint64_t)tri.timer + 1;
    if ((uint64_t)noi.timer + 1 < k) k = (uint64_t)noi.timer + 1;
    if ((uint64_t)dmc.timer + 1 < k) k = (uint64_t)dmc.timer + 1;
    double ts = cyc_per_sample * rate_adj;
    double need = ts - samp_phase;                         /* smallest j with samp_phase + j >= ts */
    uint64_t j = need <= 1 ? 1 : (uint64_t)need;
    while (j > 1 && samp_phase + (double)(j - 1) >= ts) j--;
    while (samp_phase + (double)j < ts) j++;
    return j < k ? j : k;
}
static void apu_sync(uint64_t target) {
    while (apu_cyc < target) {
        uint64_t k = apu_quiet(target - apu_cyc);
        if (k > 1) {                                       /* k-1 quiet cycles in one go */
            uint64_t s = k - 1;
            mix_update();
            uint64_t odd = (apu_cyc + s + 1) / 2 - (apu_cyc + 1) / 2;   /* odd cycles in apu_cyc+1 .. apu_cyc+s */
            pu[0].timer -= odd; pu[1].timer -= odd;
            tri.timer -= s; noi.timer -= s; dmc.timer -= s;
            apu_cyc += s; fc_cyc += (int)s;
            for (uint64_t i = 0; i < s; i++) samp_acc += mix_cache;
            samp_cnt += (double)s; samp_phase += (double)s;
        }
        apu_cyc++;
        /* frame counter */
        fc_cyc++;
        if (!fc_mode5) {
            if (fc_cyc == 7457 || fc_cyc == 22371) { quarter_frame(); mix_dirty = 1; }
            else if (fc_cyc == 14913) { quarter_frame(); half_frame(); mix_dirty = 1; }
            else if (fc_cyc == 29829) { quarter_frame(); half_frame(); mix_dirty = 1; if (!fc_inhibit) frame_irq = 1; }
            else if (fc_cyc >= 29830) { fc_cyc = 0; if (!fc_inhibit) frame_irq = 1; }
        } else {
            if (fc_cyc == 7457 || fc_cyc == 22371) { quarter_frame(); mix_dirty = 1; }
            else if (fc_cyc == 14913 || fc_cyc == 37281) { quarter_frame(); half_frame(); mix_dirty = 1; }
            else if (fc_cyc >= 37282) fc_cyc = 0;
        }
        /* timers */
        if (apu_cyc & 1) {
            for (int i = 0; i < 2; i++) {
                if (pu[i].timer == 0) { pu[i].timer = pu[i].per; pu[i].seq = (pu[i].seq + 1) & 7; mix_dirty = 1; }
                else pu[i].timer--;
            }
        }
        if (tri.timer == 0) {
            tri.timer = tri.per;
            if (tri.len && tri.lin && tri.per >= 2) { tri.seq = (tri.seq + 1) & 31; mix_dirty = 1; }
        } else tri.timer--;
        if (noi.timer == 0) {
            noi.timer = noise_per[noi.per];
            uint16_t fb = (uint16_t)((noi.lfsr ^ (noi.lfsr >> (noi.mode ? 6 : 1))) & 1);
            noi.lfsr = (uint16_t)((noi.lfsr >> 1) | (fb << 14));
            mix_dirty = 1;
        } else noi.timer--;
        if (dmc.timer == 0) {
            dmc.timer = dmc.per;
            mix_dirty = 1;
            if (!dmc.silence) {
                if (dmc.shift & 1) { if (dmc.out <= 125) dmc.out += 2; }
                else if (dmc.out >= 2) dmc.out -= 2;
            }
            dmc.shift >>= 1;
            if (dmc.bits == 0 || --dmc.bits == 0) {
                dmc.bits = 8;
                if (dmc.buf_full) { dmc.silence = 0; dmc.shift = dmc.buf; dmc.buf_full = 0; }
                else dmc.silence = 1;
            }
            dmc_fetch();
        } else dmc.timer--;
        /* mix */
        mix_update();
        samp_acc += mix_cache;
        samp_cnt += 1;
        samp_phase += 1;
        if (samp_phase >= cyc_per_sample * rate_adj) {
            samp_phase -= cyc_per_sample * rate_adj;
            push_sample((float)(samp_acc / samp_cnt) - 0.25f);
            samp_acc = samp_cnt = 0;
        }
    }
}

static void apu_write(uint16_t a, uint8_t val) {
    apu_sync(eff_now());
    mix_dirty = 1;
    if (a < 0x4008) {
        pulse_t *p = &pu[(a >> 2) & 1];
        switch (a & 3) {
        case 0: p->duty = val >> 6; p->halt = (val >> 5) & 1; p->constvol = (val >> 4) & 1; p->vol = val & 15; break;
        case 1: p->sw_en = val >> 7; p->sw_per = (val >> 4) & 7; p->sw_neg = (val >> 3) & 1; p->sw_shift = val & 7; p->sw_reload = 1; break;
        case 2: p->per = (uint16_t)((p->per & 0x700) | val); break;
        case 3: p->per = (uint16_t)((p->per & 0xFF) | ((val & 7) << 8));
                if (p->enabled) p->len = len_table[val >> 3];
                p->seq = 0; p->env_start = 1; break;
        }
        return;
    }
    switch (a) {
    case 0x4008: tri.halt = val >> 7; tri.lin_reload_val = val & 0x7F; break;
    case 0x400A: tri.per = (uint16_t)((tri.per & 0x700) | val); break;
    case 0x400B: tri.per = (uint16_t)((tri.per & 0xFF) | ((val & 7) << 8));
                 if (tri.enabled) tri.len = len_table[val >> 3];
                 tri.lin_reload = 1; break;
    case 0x400C: noi.halt = (val >> 5) & 1; noi.constvol = (val >> 4) & 1; noi.vol = val & 15; break;
    case 0x400E: noi.mode = val >> 7; noi.per = val & 15; break;
    case 0x400F: if (noi.enabled) noi.len = len_table[val >> 3]; noi.env_start = 1; break;
    case 0x4010: dmc.irq_en = val >> 7; dmc.loop = (val >> 6) & 1; dmc.per = dmc_rate[val & 15];
                 if (!dmc.irq_en) dmc.irq = 0; break;
    case 0x4011: dmc.out = val & 0x7F; break;
    case 0x4012: dmc.start = (uint16_t)(0xC000 + val * 64); break;
    case 0x4013: dmc.len = (uint16_t)(val * 16 + 1); break;
    case 0x4015:
        pu[0].enabled = val & 1; if (!pu[0].enabled) pu[0].len = 0;
        pu[1].enabled = (val >> 1) & 1; if (!pu[1].enabled) pu[1].len = 0;
        tri.enabled = (val >> 2) & 1; if (!tri.enabled) tri.len = 0;
        noi.enabled = (val >> 3) & 1; if (!noi.enabled) noi.len = 0;
        dmc.irq = 0;
        if (val & 0x10) { if (!dmc.remain) { dmc.cur_addr = dmc.start; dmc.remain = dmc.len; dmc_fetch(); } }
        else dmc.remain = 0;
        break;
    case 0x4017:
        fc_mode5 = val >> 7; fc_inhibit = (val >> 6) & 1;
        if (fc_inhibit) frame_irq = 0;
        fc_cyc = 0;
        if (fc_mode5) { quarter_frame(); half_frame(); }
        break;
    }
}

/* ================================================================ bus */
uint8_t io_read(uint16_t a) {
    if (a < 0x4000) {
        ppu_sync();
        switch (a & 7) {
        case 2: {
            if (fz_len && !busy_hold && ++poll_count >= 2) { end_freeze_now(); ppu_sync(); }
            uint8_t r = (uint8_t)((pstatus & 0xE0) | (openbus & 0x1F));
            pstatus &= 0x7F; wlatch = 0;
            return openbus = r;
        }
        case 4: return openbus = oam[oamaddr];
        case 7: {
            poll_count = 0;
            uint16_t ad = v & 0x3FFF;
            uint8_t r;
            if (ad >= 0x3F00) { r = (uint8_t)((openbus & 0xC0) | pal[pal_index(ad)]); rbuf = vram_read((uint16_t)(ad - 0x1000)); }
            else { r = rbuf; rbuf = vram_read(ad); }
            v = (uint16_t)((v + ((pctrl & 4) ? 32 : 1)) & 0x7FFF);
            return openbus = r;
        }
        default: return openbus;
        }
    }
    if (a == 0x4015) {
        apu_sync(eff_now());
        uint8_t r = (uint8_t)((pu[0].len ? 1 : 0) | (pu[1].len ? 2 : 0) | (tri.len ? 4 : 0) | (noi.len ? 8 : 0) |
                              (dmc.remain ? 16 : 0) | (frame_irq ? 0x40 : 0) | (dmc.irq ? 0x80 : 0));
        frame_irq = 0;
        return r;
    }
    if (a == 0x4016 || a == 0x4017) {
        int i = a & 1;
        if (pad_strobe) return (uint8_t)(0x40 | (pad_state[i] & 1));
        uint8_t r = pad_shift[i] & 1;
        pad_shift[i] = (uint8_t)((pad_shift[i] >> 1) | 0x80);
        return (uint8_t)(0x40 | r);
    }
    if (a >= 0x6000 && a < 0x8000) { if (a < 0x6100) sram_stat[a - 0x6000][sram_inside ? 0 : 2]++; return sram[a - 0x6000]; }
    if (a >= 0x8000) return rd(a);
    return 0x40;
}

void io_write(uint16_t a, uint8_t val) {
    if (a >= 0x8000) {                       /* UNROM bank select */
        bank = (val & 0x0F) % nbanks;
        prg_bank = (uint8_t *)prg + bank * 0x4000;
        return;
    }
    if (a < 0x4000) {
        ppu_sync();
        poll_count = 0;
        openbus = val;
        switch (a & 7) {
        case 0:
            if (!(pctrl & 0x80) && (val & 0x80) && (pstatus & 0x80)) { nmi_pending = 1; evt = 0; }
            pctrl = val; t = (uint16_t)((t & ~0x0C00) | ((val & 3) << 10)); break;
        case 1: pmask = val; break;
        case 3: oamaddr = val; break;
        case 4: oam[oamaddr++] = val; break;
        case 5:
            if (!wlatch) { t = (uint16_t)((t & ~0x1F) | (val >> 3)); fine_x = val & 7; }
            else t = (uint16_t)((t & ~0x73E0) | ((val & 7) << 12) | ((val & 0xF8) << 2));
            wlatch ^= 1; break;
        case 6:
            if (!wlatch) t = (uint16_t)((t & 0xFF) | ((val & 0x3F) << 8));
            else { t = (uint16_t)((t & 0x7F00) | val); v = t; }
            wlatch ^= 1; break;
        case 7:
            if (nt_log && (v & 0x3FFF) >= 0x2000 && (v & 0x3FFF) < 0x3000) {
                uint16_t q = nt_index(v); printf("NT cam=%d q=%03X inc=%d m=%02X%02X st=%02X%02X\n", ram[0x2E] | ram[0x2F] << 8, q, (pctrl & 4) ? 32 : 1, ram[0x18], ram[0x19], ram[0x28], ram[0x46]);
            }
            vram_write(v, val);
            v = (uint16_t)((v + ((pctrl & 4) ? 32 : 1)) & 0x7FFF); break;
        }
        return;
    }
    if (a == 0x4014) {                       /* sprite DMA */
        for (int i = 0; i < 256; i++) oam[(oamaddr + i) & 0xFF] = rd((uint16_t)(val << 8 | i));
        for (int i = 0; i < 64; i++) oam_owner[((oamaddr >> 2) + i) & 63] = val == 2 ? rt_oam_owner_buf[i] : 0;
        cyc += 513 + (cyc & 1);
        return;
    }
    if (a == 0x4016) {
        pad_strobe = val & 1;
        if (pad_strobe) { pad_shift[0] = pad_state[0]; pad_shift[1] = pad_state[1]; }
        return;
    }
    if (a >= 0x4000 && a <= 0x4017) { apu_write(a, val); return; }
    if (a >= 0x6000 && a < 0x8000) { if (a < 0x6100) sram_stat[a - 0x6000][sram_inside ? 1 : 3]++; sram[a - 0x6000] = val; }
}

/* ================================================================ interrupts / dispatch */
static void set_next_event(void) {
    if (busy_hold) { evt = cyc + 128; if (evt > fz_start + fz_len) evt = fz_start + fz_len; return; }
    if (fz_len) { evt = fz_start + fz_len; return; }
    /* next scanline boundary, in CPU cycles */
    uint64_t dots_left = 341 - dot;
    evt = cyc + dots_left / 3 + 1;
}

int cpu_service(void) {
    if (in_call) { evt = ~0ull; return 0; }
    if (busy_hold && (!ram[BUSY_FLAG] || cyc >= fz_start + fz_len)) {
        busy_hold = 0; busy_done = 1;                      /* the game finished: start the frame now */
        { uint64_t used = cyc - fz_start; if (used > rt_busy_max) rt_busy_max = used; rt_busy_frames++; }
        if (ram[BUSY_FLAG]) { rt_busy_cap_pc = pc; rt_busy_cap_bank = bank; rt_busy_caps++; }   /* gave up waiting */
        end_freeze_now();
    }
    ppu_sync();
    if (frame_done) { evt = 0; return 1; }
    if (nmi_pending) {
        nmi_pending = 0;
        PUSH(pc >> 8); PUSH(pc & 0xFF); PUSH(GETP(0)); fI = 1;
        pc = (uint16_t)(prg_fixed[0x3FFA] | (prg_fixed[0x3FFB] << 8));
        cyc += 7;
        set_next_event();
        return 1;
    }
    if ((frame_irq || dmc.irq) && !fI) {
        PUSH(pc >> 8); PUSH(pc & 0xFF); PUSH(GETP(0)); fI = 1;
        pc = (uint16_t)(prg_fixed[0x3FFE] | (prg_fixed[0x3FFF] << 8));
        cyc += 7;
        set_next_event();
        return 1;
    }
    set_next_event();
    return 0;
}

int force_interp, watch19;
static inline int is_compiled(uint16_t a) {
    if (force_interp) return 0;
    if (a >= 0xC000) { uint16_t o = a - 0xC000; return (recomp_fixed_map[o >> 3] >> (o & 7)) & 1; }
    if (a >= 0x8000 && recomp_bank_map[bank]) { uint16_t o = a - 0x8000; return (recomp_bank_map[bank][o >> 3] >> (o & 7)) & 1; }
    return 0;
}

/* profile of addresses the interpreter had to run (fed back into recomp.py) */
static uint8_t prof[16][0x4000 / 8], prof_fixed[0x4000 / 8];

static void interp_run(void) {
    do {
        if (cyc >= evt && cpu_service()) return;
        if (pc >= 0xC000) { uint16_t o = pc - 0xC000; prof_fixed[o >> 3] |= 1 << (o & 7); }
        else if (pc >= 0x8000) { uint16_t o = pc - 0x8000; prof[bank][o >> 3] |= 1 << (o & 7); }
        { int recomp_hook(int, uint16_t); uint16_t at = pc; if (recomp_hook(bank, at) && pc != at) continue; }
        if (force_interp && pc == 0x80E0 && bank == 8) { sram_inside = 1; sram_p2S = S; }
        if (force_interp && getenv("CV_ORDER") && ((pc == 0x9809 && bank == 6) || pc == 0xCEFA || pc == 0xCEFD || (pc == 0x9928 && bank == 6) || (pc == 0x8596 && bank == 8) || pc == 0xC052)) {
            static int n; if (pc != 0xC052 && n++ < 40) fprintf(stderr, "ORDER %04X bank %d line %d sram6024=%02X\n", pc, bank, line, sram[0x24]);
        }
        if (force_interp && pc == 0x80E0 && bank == 8 && getenv("CV_WHO")) {
            static int n; if (n++ < 3) fprintf(stderr, "80E0 called, stack: %02X%02X %02X%02X %02X%02X line %d\n",
                ram[0x100 | (uint8_t)(S + 2)], ram[0x100 | (uint8_t)(S + 1)], ram[0x100 | (uint8_t)(S + 4)], ram[0x100 | (uint8_t)(S + 3)],
                ram[0x100 | (uint8_t)(S + 6)], ram[0x100 | (uint8_t)(S + 5)], line);
        }
        { uint16_t at = pc; int b = bank; uint8_t s18 = ram[0x18], s19 = ram[0x19];
          interp_step();
          if (watch19 && (ram[0x19] != s19 || ram[0x18] != s18)) fprintf(stderr, "STATE %02X%02X -> %02X%02X at %04X bank %d (P2 turn %d)\n", s18, s19, ram[0x18], ram[0x19], at, b, sram_inside); }
        if (sram_inside && S >= (uint8_t)(sram_p2S + 2)) sram_inside = 0;
        nes_interp_count++;
    } while (!is_compiled(pc));
}

#include <stdlib.h>
static uint32_t trace_counts[0x800][4];
static uint16_t trace_pcs[0x800][4];
uint16_t trace_lo = 0xFFFF, trace_hi = 0;
void trace_rd(uint16_t a) {
    if (a < trace_lo || a > trace_hi) return;
    a &= 0x7FF;
    for (int i = 0; i < 4; i++) {
        if (trace_counts[a][i] && trace_pcs[a][i] == pc) { trace_counts[a][i]++; return; }
        if (!trace_counts[a][i]) { trace_pcs[a][i] = pc; trace_counts[a][i] = 1; return; }
    }
}
void trace_dump(void) {
    for (int a = 0; a < 0x800; a++) for (int i = 0; i < 4; i++)
        if (trace_counts[a][i]) fprintf(stderr, "rd %03X pc %04X bank %d? n=%u\n", a, trace_pcs[a][i], 0, trace_counts[a][i]);
}
/* Call a 6502 subroutine from C, between frames. Interrupts and time are frozen
   for the duration; the caller saves/restores any zero-page temporaries it cares about. */
uint8_t nes_call_carry;
int nes_call(uint16_t addr, uint8_t a, uint8_t x, uint8_t y, int use_bank) {
    uint8_t sA = A, sX = X, sY = Y, sS = S, sP = GETP(0);
    uint16_t spc = pc; uint64_t scyc = cyc, sevt = evt;
    int sbank = bank, sdone = frame_done;
    uint8_t sbankvar = ram[0x27];
    in_call = 1; frame_done = 0; evt = ~0ull;
    PUSH(0xFF); PUSH(0xFE);               /* RTS lands on $FFFF: our sentinel */
    pc = addr; A = a; X = x; Y = y;
    if (use_bank >= 0) { bank = use_bank; prg_bank = (uint8_t *)prg + bank * 0x4000; ram[0x27] = (uint8_t)use_bank; }
    long guard = 0;
    while (pc != 0xFFFF && guard < 2000000) {
        if (!is_compiled(pc)) { interp_step(); guard++; }
        else if (pc >= 0xC000) recomp_fixed_fn();
        else recomp_bank_fn[bank]();
        guard++;
    }
    int ret = A;
    nes_call_carry = fC;                  /* the routine's carry, for callers that need it */
    A = sA; X = sX; Y = sY; S = sS; SETP(sP);
    pc = spc; cyc = scyc; evt = sevt; frame_done = sdone; in_call = 0;
    bank = sbank; prg_bank = (uint8_t *)prg + bank * 0x4000; ram[0x27] = sbankvar;
    return guard >= 2000000 ? -1 : ret;
}

void xp_frame(void);
void nes_run_frame(void) {
    frame_done = 0;
    while (!frame_done) {
        if (!is_compiled(pc)) interp_run();
        else if (pc >= 0xC000) recomp_fixed_fn();
        else recomp_bank_fn[bank]();
    }
    xp_frame();
}
const uint8_t *rt_chr(void) { return chr; }
const uint8_t *rt_ntram(void) { return ntram; }
uint16_t rt_hud_bgtab(void) { return hud_bgtab; }
int rt_vmirror(void) { return vmirror; }
uint8_t rt_pctrl(void) { return pctrl; }
const uint8_t *rt_pal(void) { return pal; }
const uint8_t *rt_prg(void) { return prg; }
uint32_t rt_rgb(int i) { return 0xFF000000u | nes_rgb[i & 63]; }
int rt_split_line(void) { return split_line; }
uint8_t rt_sram_read(uint16_t a) { return sram[a - 0x6000]; }
void rt_sram_write(uint16_t a, uint8_t v) { sram[a - 0x6000] = v; }
static uint8_t xpads[6];                  /* players 3-8 */
uint8_t rt_xpad(int i) { return i >= 0 && i < 6 ? xpads[i] : 0; }
uint8_t rt_pad(int i) { return pad_state[i & 1]; }

void nes_profile_dump(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < 0x4000; i++) if ((prof_fixed[i >> 3] >> (i & 7)) & 1) fprintf(f, "F %04X\n", 0xC000 + i);
    for (int b = 0; b < 16; b++)
        for (int i = 0; i < 0x4000; i++) if ((prof[b][i >> 3] >> (i & 7)) & 1) fprintf(f, "%d %04X\n", b, 0x8000 + i);
    fclose(f);
}

/* ================================================================ setup */
static uint8_t rom_copy[0x40000];

const char *nes_load(const uint8_t *rom, size_t len, const nes_config *c) {
    if (len < 16 || memcmp(rom, "NES\x1a", 4)) return "not an NES ROM";
    if (!nes_rgb[0x30]) nes_set_picture(0, 100, 0, 100, 100);
    int mapper = (rom[6] >> 4) | (rom[7] & 0xF0);
    if (mapper != 2) return "wrong mapper";
    size_t prglen = (size_t)rom[4] * 0x4000;
    if (prglen > sizeof rom_copy || len < 16 + prglen) return "bad ROM size";
    if ((int)rom[4] != recomp_nbanks) return "this ROM is not the one the port was built from";
    memcpy(rom_copy, rom + 16, prglen);
    /* the recompiled code has this exact ROM baked in, so refuse any other */
    extern int sha1_hex_matches(const uint8_t *, size_t, const char *);
    if (!sha1_hex_matches(rom_copy, prglen, recomp_rom_sha1)) return "this ROM is not the one the port was built from";
    extern void xp_patch_rom(uint8_t *, size_t);
    xp_patch_rom(rom_copy, prglen);                 /* English title screen text */
    prg = rom_copy;
    nbanks = rom[4];
    vmirror = rom[6] & 1;
    prg_fixed = rom_copy + (nbanks - 1) * 0x4000;
    if (c) cfg = *c;
    for (int i = 0; i < 31; i++) pulse_mix[i] = i ? (float)(95.52 / (8128.0 / i + 100)) : 0;
    for (int i = 0; i < 203; i++) tnd_mix[i] = i ? (float)(163.67 / (24329.0 / i + 100)) : 0;
    nes_reset();
    return 0;
}

void nes_set_config(const nes_config *c) {
    cfg = *c;
    cyc_per_sample = 1789773.0 / (cfg.sample_rate ? cfg.sample_rate : 48000);
}

uint8_t nes_peek(uint16_t addr) { return ram[addr & 0x7FF]; }

void nes_reset(void) {
    memset(ram, 0, sizeof ram);
    memset(&pu, 0, sizeof pu); memset(&tri, 0, sizeof tri); memset(&noi, 0, sizeof noi); memset(&dmc, 0, sizeof dmc);
    noi.lfsr = 1; dmc.per = dmc_rate[0]; dmc.bits = 8;
    pctrl = pmask = pstatus = 0; v = t = 0; wlatch = 0;
    line = 0; dot = 0;
    bank = 0; prg_bank = (uint8_t *)prg;
    A = X = Y = 0; S = 0xFD; fI = 1; fC = fZ = fN = fV = fD = 0;
    pc = (uint16_t)(prg_fixed[0x3FFC] | (prg_fixed[0x3FFD] << 8));
    cyc = 7; evt = 0; dot_total = 21; apu_cyc = 7; stall_total = 0; fz_len = 0; busy_hold = busy_done = 0;
    cyc_per_sample = 1789773.0 / (cfg.sample_rate ? cfg.sample_rate : 48000);
}

void nes_set_buttons(int p, uint8_t b) {
    /* a keyboard can press opposite directions at once; the game was never meant to see that */
    if ((b & (BTN_LEFT | BTN_RIGHT)) == (BTN_LEFT | BTN_RIGHT)) b &= (uint8_t)~(BTN_LEFT | BTN_RIGHT);
    if ((b & (BTN_UP | BTN_DOWN)) == (BTN_UP | BTN_DOWN)) b &= (uint8_t)~(BTN_UP | BTN_DOWN);
    if (p >= 2) { if (p < 8) xpads[p - 2] = b; } else pad_state[p & 1] = b;
}

int nes_audio_available(void) {
    return (int)(__atomic_load_n(&ring_w, __ATOMIC_ACQUIRE) - __atomic_load_n(&ring_r, __ATOMIC_ACQUIRE));
}
int nes_audio_read(int16_t *out, int n) {
    uint32_t r = __atomic_load_n(&ring_r, __ATOMIC_RELAXED);
    uint32_t avail = __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE) - r;
    if ((uint32_t)n > avail) n = (int)avail;
    for (int i = 0; i < n; i++) out[i] = ring[(r + i) % RING];
    __atomic_store_n(&ring_r, r + (uint32_t)n, __ATOMIC_RELEASE);
    return n;
}
void nes_audio_rate_adjust(double ratio) { rate_adj = ratio; }

/* ================================================================ save states */
#define STATE_ITEMS(X_) \
    X_(A) X_(X) X_(Y) X_(S) X_(fC) X_(fZ) X_(fN) X_(fV) X_(fI) X_(fD) X_(pc) X_(cyc) X_(ram) X_(bank) \
    X_(sram) X_(chr) X_(ntram) X_(pal) X_(oam) X_(pctrl) X_(pmask) X_(pstatus) X_(oamaddr) X_(fine_x) \
    X_(wlatch) X_(rbuf) X_(openbus) X_(v) X_(t) X_(line) X_(dot) X_(dot_total) X_(nmi_pending) X_(s0_dot) \
    X_(stall_total) X_(fz_start) X_(fz_len) X_(busy_hold) X_(busy_done) X_(pu) X_(tri) X_(noi) X_(dmc) X_(fc_mode5) X_(fc_inhibit) \
    X_(frame_irq) X_(fc_cyc) X_(apu_cyc)
#define SZ(n) + sizeof(n)
size_t xp_state_size(void); void xp_state_save(uint8_t *); void xp_state_load(const uint8_t *);
size_t nes_state_size(void) { return 0 STATE_ITEMS(SZ) + xp_state_size(); }
#define SAVE(n) memcpy(p, &(n), sizeof(n)); p += sizeof(n);
#define LOAD(n) memcpy(&(n), p, sizeof(n)); p += sizeof(n);
void nes_state_save(uint8_t *p) { STATE_ITEMS(SAVE) xp_state_save(p); }
void nes_state_load(const uint8_t *p) {
    STATE_ITEMS(LOAD)
    xp_state_load(p);
    prg_bank = (uint8_t *)prg + bank * 0x4000;
    evt = 0;
}

const uint8_t *nes_debug_oam(void) { return oam; }
