/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
/* Test harness: runs the port without a window, with scripted input.
   usage: cv_headless ROM FRAMES SCRIPT OUTDIR
   SCRIPT lines: "<frame> <buttons-hex>" (held until the next line), "shot <frame>" */
#include "nes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void save_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 256 240 255\n");
    for (int i = 0; i < 256 * 240; i++) {
        uint32_t c = nes_framebuffer[i];
        uint8_t px[3] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: %s ROM FRAMES SCRIPT OUTDIR [extra_cycles] [sprite_limit]\n", argv[0]); return 1; }
    FILE *f = fopen(argv[1], "rb");
    static uint8_t rom[1 << 20];
    size_t n = fread(rom, 1, sizeof rom, f); fclose(f);
    nes_config cfg = {0, 0, 48000};
    if (argc > 5) cfg.extra_cycles = atoi(argv[5]);
    if (argc > 6) cfg.sprite_limit = atoi(argv[6]);
    const char *err = nes_load(rom, n, &cfg);
    if (err) { fprintf(stderr, "load: %s\n", err); return 1; }
    int frames = atoi(argv[2]);
    extern int force_interp; extern uint16_t trace_lo, trace_hi; extern void trace_dump(void);
    if (getenv("CV_TRACE_RANGE")) { force_interp = 1; sscanf(getenv("CV_TRACE_RANGE"), "%hx-%hx", &trace_lo, &trace_hi); }
    int btn_frame[4096], btn_val[4096], nb = 0, shots[4096], ns = 0;
    FILE *s = fopen(argv[3], "r");
    char line[256];
    while (s && fgets(line, sizeof line, s)) {
        int a, b;
        if (sscanf(line, "shot %d", &a) == 1) shots[ns++] = a;
        else if (sscanf(line, "%d %x", &a, &b) == 2) { btn_frame[nb] = a; btn_val[nb++] = b; }
    }
    if (s) fclose(s);
    char wavpath[512]; snprintf(wavpath, sizeof wavpath, "%s/audio.raw", argv[4]);
    FILE *wav = fopen(wavpath, "wb");
    int bi = 0; uint8_t cur = 0;
    clock_t t0 = clock();
    { extern int nt_log; nt_log = getenv("CV_NTLOG") != 0; }
    int fr0 = 0;
    if (getenv("CV_LOADSTATE")) {   /* "file:frame": start from a saved state, at that frame of the script */
        char path[512]; int f = 0; strncpy(path, getenv("CV_LOADSTATE"), 511); path[511] = 0;
        char *c = strrchr(path, ':'); if (c) { *c = 0; f = atoi(c + 1); }
        FILE *sf = fopen(path, "rb"); size_t sz = nes_state_size(); uint8_t *sb = malloc(sz);
        if (sf && fread(sb, 1, sz, sf) == sz) { nes_state_load(sb); fr0 = f; } else fprintf(stderr, "LOADSTATE failed\n");
        if (sf) fclose(sf); free(sb);
    }
    for (int fr = fr0; fr < frames; fr++) {
        while (bi < nb && btn_frame[bi] <= fr) cur = (uint8_t)btn_val[bi++];
        nes_set_buttons(0, (getenv("CV_P2ONLY") || (getenv("CV_P1IDLE") && fr >= atoi(getenv("CV_P1IDLE")))) ? 0 : cur);
        if (getenv("CV_XRAND") && !(getenv("CV_UNJOIN") && fr >= atoi(getenv("CV_UNJOIN")))) {
            static uint32_t rs = 0; static uint8_t rb[6]; static int rleft[6];
            int xn = getenv("CV_XN") ? atoi(getenv("CV_XN")) : 2;
            if (!rs) rs = (uint32_t)atoi(getenv("CV_XRAND")) * 2654435761u + 1;
            static const uint8_t pool[] = {0x80, 0x40, 0x81, 0x41, 0x82, 0x42, 0x10, 0x20, 0x90, 0x50, 0xA0, 0x60, 0x02, 0x12, 0x01, 0x00};
            for (int k = 0; k < xn && k < 6; k++) {
                if (--rleft[k] <= 0) { rs = rs * 1103515245u + 12345u; rb[k] = pool[(rs >> 16) % sizeof pool]; rleft[k] = 6 + (int)((rs >> 8) % 40); }
                uint8_t b = rb[k];
                if (fr >= 1000 + k * 10 && fr < 1004 + k * 10 && !getenv("CV_XNOJOIN")) b = 8;
                if (getenv("CV_XMIRROR") && fr >= atoi(getenv("CV_XMIRROR")) && !(fr >= 1000 + k * 10 && fr < 1004 + k * 10)) b = cur;
                nes_set_buttons(2 + k, b);
            }
        } if (getenv("CV_PAD2") || getenv("CV_P2ONLY")) nes_set_buttons(1, (getenv("CV_P2IDLE") && fr >= atoi(getenv("CV_P2IDLE"))) ? 0 : cur); if (getenv("CV_P3FROM")) { int from = atoi(getenv("CV_P3FROM")); nes_set_buttons(2, (uint8_t)((fr >= 1000 && fr < 1004) ? 8 : (fr >= from ? cur : 0))); } else if (getenv("CV_P3BTN")) { int pf = getenv("CV_P3PULSE") ? atoi(getenv("CV_P3PULSE")) : -100; nes_set_buttons(2, (uint8_t)(strtol(getenv("CV_P3BTN"),0,16) | ((fr >= 1000 && fr < 1004) ? 8 : 0) | ((fr >= pf && fr < pf + 6) ? 0x12 : 0))); } else if (getenv("CV_P3")) nes_set_buttons(2, (uint8_t)(cur | ((fr >= 1000 && fr < 1004) ? 8 : 0))); if (getenv("CV_P4")) nes_set_buttons(3, (uint8_t)((cur ^ (cur & 0xC0 ? 0xC0 : 0)) | ((fr >= 1010 && fr < 1014) ? 8 : 0)));
        if (getenv("CV_BOT2") && fr >= 1070) {   /* a stair-seeking player 2 (testing): explores, tries stairs, climbs them all the way */
            extern uint8_t rt_sram_read(uint16_t);
            static uint32_t rs; static int dir = 1, vdir = 1, stuck, lastx = -1, probe, onstairs_v;
            if (!rs) rs = (uint32_t)atoi(getenv("CV_BOT2")) * 2654435761u + 7;
            rs = rs * 1103515245u + 12345u;
            int x = rt_sram_read(0x6049), st = rt_sram_read(0x6052);
            uint8_t b = 0;
            if (st == 0x04) {                          /* on stairs: keep going the same way */
                if (!onstairs_v) onstairs_v = vdir;
                b = onstairs_v > 0 ? BTN_UP : BTN_DOWN;
                b |= dir > 0 ? BTN_RIGHT : BTN_LEFT;
            } else {
                onstairs_v = 0;
                static int jumps;
                if (x == lastx) { if (++stuck > 45) { if (jumps < 3) { jumps++; stuck = 20; } else { dir = -dir; stuck = 0; jumps = 0; } } }
                else { stuck = 0; if (x % 64 == 0) jumps = 0; }
                if (((rs >> 16) % 4000) == 0) dir = -dir;    /* turn around now and then (and at walls) */
                if (++probe % 24 < 6) { vdir = (probe / 24) % 2 ? 1 : -1; b = vdir > 0 ? BTN_UP : BTN_DOWN; b |= dir > 0 ? BTN_RIGHT : BTN_LEFT; }
                else b = dir > 0 ? BTN_RIGHT : BTN_LEFT;
                if (((rs >> 8) % 97) == 0) b |= BTN_A;     /* the odd jump */
                if (stuck >= 20 && stuck < 32) b = (dir > 0 ? BTN_RIGHT : BTN_LEFT) | BTN_A;   /* blocked: try jumping up over it */
            }
            lastx = x;
            nes_set_buttons(1, b);
        }
        if (getenv("CV_P2JOIN")) { int jf = atoi(getenv("CV_P2JOIN")); if (fr >= jf && fr < jf + 4) nes_set_buttons(1, BTN_START); else if (fr == jf + 4) nes_set_buttons(1, 0); }
        if (getenv("CV_KILL")) { extern uint8_t ram[0x800]; extern uint8_t rt_sram_read(uint16_t); extern void rt_sram_write(uint16_t, uint8_t);
            int kf = atoi(getenv("CV_KILL"));
            if (fr == kf) { ram[0x45] = 0; ram[0x44] = 0; if (getenv("CV_LAST")) { ram[0x2A] = (uint8_t)atoi(getenv("CV_LAST")); if (getenv("CV_LASTP2")) rt_sram_write(0x6028, 0); } }   /* player 1 */
            if (fr == kf && getenv("CV_KILLX")) { extern void xp_debug_kill(void); xp_debug_kill(); }
            if (fr == kf + (getenv("CV_KILL2") ? atoi(getenv("CV_KILL2")) : 0)) { rt_sram_write(0x600C, 0); }   /* player 2 */
        }
        if (getenv("CV_MODELOG")) { extern uint8_t ram[0x800]; static uint32_t last = 0xFFFFFFFF;
            uint32_t k = ram[0x18] << 24 | ram[0x19] << 16 | ram[0x28] << 8 | ram[0x46];
            if (k != last) printf("M%d mode=%02X/%02X stage=%02X area=%02X x=%d y=%d\n", fr, ram[0x18], ram[0x19], ram[0x28], ram[0x46], ram[0x38C], ram[0x354]); last = k; }
        if (getenv("CV_RAMSET")) { extern uint8_t ram[0x800];   /* "frame:addr:val,...": main RAM */
            char tmp[256]; strncpy(tmp, getenv("CV_RAMSET"), 255); tmp[255] = 0;
            for (char *t = strtok(tmp, ","); t; t = strtok(0, ",")) { int f, ad, v; if (sscanf(t, "%d:%x:%x", &f, &ad, &v) == 3 && f == fr) ram[ad & 0x7FF] = (uint8_t)v; } }
        if (getenv("CV_SRAMSET")) { extern void rt_sram_write(uint16_t, uint8_t);   /* "frame:addr:val,..." */
            char tmp[256]; strncpy(tmp, getenv("CV_SRAMSET"), 255); tmp[255] = 0;
            for (char *t = strtok(tmp, ","); t; t = strtok(0, ",")) { int f, ad, v; if (sscanf(t, "%d:%x:%x", &f, &ad, &v) == 3 && f == fr) rt_sram_write((uint16_t)ad, (uint8_t)v); } }
        if (getenv("CV_P2PRESS")) { char tmp[256]; strncpy(tmp, getenv("CV_P2PRESS"), 255); tmp[255] = 0;   /* "f1,f2,...": player 2 taps Start */
            for (char *t = strtok(tmp, ","); t; t = strtok(0, ",")) { int f = atoi(t); if (fr >= f && fr < f + 4) nes_set_buttons(1, BTN_START); else if (fr == f + 4) nes_set_buttons(1, 0); } }
        if (getenv("CV_KILLP2") && fr == atoi(getenv("CV_KILLP2"))) { extern void rt_sram_write(uint16_t, uint8_t); rt_sram_write(0x600C, 0); }
        if (getenv("CV_KILLP1") && fr == atoi(getenv("CV_KILLP1"))) { extern uint8_t ram[0x800]; ram[0x45] = 0; }
        if (getenv("CV_DOORREV") && fr == atoi(getenv("CV_DOORREV"))) { extern void xp_debug_door(void); xp_debug_door(); }
        if (getenv("CV_UNJOIN") && fr == atoi(getenv("CV_UNJOIN"))) { extern void xp_debug_unjoin(void); xp_debug_unjoin(); }
        if (getenv("CV_SETSUB") && fr >= 1100) { extern uint8_t ram[0x800]; ram[0x15B] = (uint8_t)strtol(getenv("CV_SETSUB"), 0, 16); if (getenv("CV_SETMUL")) ram[0x64] = (uint8_t)atoi(getenv("CV_SETMUL")); if (getenv("CV_SETHP")) ram[0x45] = (uint8_t)atoi(getenv("CV_SETHP")); }
        if (getenv("CV_XSET") && fr == 1100) { extern void xp_debug_set(int, int, int);   /* "i:addr:val,..." */
            char tmp[256]; strncpy(tmp, getenv("CV_XSET"), 255); tmp[255] = 0;
            for (char *t = strtok(tmp, ","); t; t = strtok(0, ",")) { int i, a, v; if (sscanf(t, "%d:%x:%x", &i, &a, &v) == 3) xp_debug_set(i, a, v); } }
        { struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
          nes_run_frame();
          if (getenv("CV_SAVEAT")) { char path[512]; int f = -1; strncpy(path, getenv("CV_SAVEAT"), 511); path[511] = 0;   /* "frame:file" */
              char *c = strchr(path, ':'); if (c) { *c = 0; f = atoi(path); memmove(path, c + 1, strlen(c + 1) + 1); }
              if (fr == f) { size_t sz = nes_state_size(); uint8_t *sb = malloc(sz); nes_state_save(sb); FILE *sf = fopen(path, "wb"); if (sf) { fwrite(sb, 1, sz, sf); fclose(sf); } free(sb); } }
          clock_gettime(CLOCK_MONOTONIC, &b);
          if (getenv("CV_FTIME")) { double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6; if (ms > atof(getenv("CV_FTIME"))) printf("SLOW %d %.2fms\n", fr, ms); } }
        if (getenv("CV_OAMHUD") && fr == atoi(getenv("CV_HUDDUMP"))) { extern const uint8_t *nes_debug_oam(void); const uint8_t *o = nes_debug_oam();
            printf("oam:"); for (int i = 0; i < 64; i++) if (o[i*4] < 0x30) printf(" [y%02X t%02X a%02X x%02X]", o[i*4], o[i*4+1], o[i*4+2], o[i*4+3]); printf("\n"); }
        if (getenv("CV_HUDDUMP") && fr == atoi(getenv("CV_HUDDUMP"))) {
            extern const uint8_t *rt_ntram(void); const uint8_t *nt = rt_ntram();
            for (int r = 0; r < 6; r++) { printf("row%d:", r); for (int c = 0; c < 32; c++) printf(" %02X", nt[r * 32 + c]); printf("\n"); }
        }
        if (getenv("CV_SCR")) { extern uint8_t ram[0x800]; printf("S%d %02X %02X%02X %02X %02X 3C=%02X 19=%02X 28=%02X 46=%02X 48=%02X 49=%02X\n", fr, ram[0x2D], ram[0x2F], ram[0x2E], ram[0x35], ram[0x36], ram[0x3C], ram[0x19], ram[0x28], ram[0x46], ram[0x48], ram[0x49]); }
        if (getenv("CV_RULES") && (fr % 30 == 0 || getenv("CV_RULES")[0] == '2')) { extern uint8_t ram[0x800]; extern uint8_t rt_sram_read(uint16_t);
            printf("R%d mode=%02X/%02X P1st=%02X P1hp=%d lives=%d 60BB=%d P2dead=%d P2hp=%d P2lives=%d timer=%02X%02X stage=%02X x1=%d y1=%d\n", fr, ram[0x18], ram[0x19], ram[0x46C], ram[0x45], ram[0x2A],
                rt_sram_read(0x60BB), rt_sram_read(0x6025), rt_sram_read(0x600C), rt_sram_read(0x6028), ram[0x43], ram[0x42], ram[0x28], ram[0x38C], ram[0x354]); }
        if (getenv("CV_COLL") && fr == atoi(getenv("CV_COLL"))) {
            extern uint8_t ram[0x800]; extern int nes_call(uint16_t, uint8_t, uint8_t, uint8_t, int);
            int wx = ram[0x40] | ram[0x41] << 8, y0 = ram[0x354];
            printf("P1 world x %d screen x %d y %d cam %d stage %02X\n", wx, ram[0x38C], y0, wx - ram[0x38C], ram[0x28]);
            uint8_t save[32]; memcpy(save, ram, 32);
            for (int dy = -48; dy <= 24; dy += 4) {
                printf("dy %+3d:", dy);
                for (int dx = -48; dx <= 48; dx += 8) {
                    ram[0x10] = (uint8_t)(y0 + dy); ram[0x11] = 0; ram[0x12] = (uint8_t)(wx + dx); ram[0x13] = (uint8_t)((wx + dx) >> 8);
                    int r = nes_call(0xF9A0, 0, 0, 0, -1);
                    printf(" %d", r);
                }
                printf("\n");
            }
            memcpy(ram, save, 32);
        }
        if (getenv("CV_WPOS") && fr % 97 == 0) { extern uint8_t ram[0x800]; extern uint8_t rt_sram_read(uint16_t); int cam = ram[0x2E] | ram[0x2F] << 8; printf("P fr=%d cam=%d p1 scr=%d world=%d  p2 scr=%d world=%d st=%02X\n", fr, cam, ram[0x38C], ram[0x40] | ram[0x41] << 8, rt_sram_read(0x6049), rt_sram_read(0x600A) | rt_sram_read(0x600B) << 8, ram[0x19]); }
        if (getenv("CV_INTERPFROM") && fr == atoi(getenv("CV_INTERPFROM"))) { extern int force_interp, watch19; force_interp = 1; watch19 = 1; }
        if (getenv("CV_LAG")) { extern uint8_t ram[0x800]; static int last = -1, lag, tot, busy; if (ram[0x19] == 6 && ram[0x18] == 5) { tot++; if (ram[0x1A] == last) { lag++; if (getenv("CV_LAGV")) { int n = 0; for (int s = 3; s < 0x14; s++) n += ram[0x434 + s] != 0; printf("LAG %d objs=%d\n", fr, n); } } } last = ram[0x1A]; if (fr == atoi(getenv("CV_LAG"))) { extern uint64_t rt_busy_max, rt_busy_frames; printf("lag frames %d of %d playing frames; busy frames %llu, longest extra %llu cycles\n", lag, tot, (unsigned long long)rt_busy_frames, (unsigned long long)rt_busy_max); } }
        if (getenv("CV_STAGE")) { extern uint8_t ram[0x800]; static int done; if (!done && ram[0x18] == 0x05 && ram[0x19] == 0x00) { done = 1; ram[0x28] = (uint8_t)strtol(getenv("CV_STAGE"), 0, 16); if (getenv("CV_FLOOR")) ram[0x46] = (uint8_t)atoi(getenv("CV_FLOOR")); } }
        if (getenv("CV_GOD2")) { extern uint8_t rt_sram_read(uint16_t); extern void rt_sram_write(uint16_t, uint8_t); if (!rt_sram_read(0x6025)) rt_sram_write(0x600C, 0x40); }   /* player 2 can't be hurt */
        if (getenv("CV_GOD")) { extern uint8_t ram[0x800]; extern void rt_sram_write(uint16_t, uint8_t); if (ram[0x45]) ram[0x45] = 0x40; rt_sram_write(0x600C, 0x40); ram[0x2A] = 5; }
        if (getenv("CV_BOSS")) { extern uint8_t ram[0x800]; printf("B%d 1A9=%02X 2E=%02X%02X 18=%02X 19=%02X x1=%d\n", fr, ram[0x1A9], ram[0x2F], ram[0x2E], ram[0x18], ram[0x19], ram[0x38C]); }
        if (getenv("CV_BOSSHP") && fr == 2900) { extern uint8_t ram[0x800]; ram[0x1A9] = (uint8_t)atoi(getenv("CV_BOSSHP")); }
        { extern int nes_no_timer; nes_no_timer = getenv("CV_NOTIMER") != 0; }
        if (getenv("CV_COLOURS") && fr == 0) { extern int nes_player_colour[8]; sscanf(getenv("CV_COLOURS"), "%d,%d,%d,%d", &nes_player_colour[0], &nes_player_colour[1], &nes_player_colour[2], &nes_player_colour[3]); }
        if (getenv("CV_PICTURE") && fr == 1) { int a, b, c, d, e; if (sscanf(getenv("CV_PICTURE"), "%d,%d,%d,%d,%d", &a, &b, &c, &d, &e) == 5) nes_set_picture(a, b, c, d, e); }
        if (getenv("CV_NOOUTLINE")) nes_outline_players = 0;
        if (getenv("CV_MAXP")) nes_max_players = atoi(getenv("CV_MAXP")); if (getenv("CV_START")) nes_start_stage = atoi(getenv("CV_START"));
        if (getenv("CV_FRZ")) { extern uint8_t ram[0x800]; static int t, n; int v = ram[0x42] | ram[0x43] << 8 | ram[0x19] << 16 | ram[0x18] << 24;
            if (v == t && ram[0x18] == 5 && ram[0x19] == 6) { if (++n == 400) printf("STALL at %d timer=%04X\n", fr, v & 0xFFFF); } else n = 0; t = v; }
        if (getenv("CV_FRZ")) { extern uint8_t ram[0x800]; static uint8_t last1a; static int same; if (ram[0x1A] == last1a) same++; else same = 0; last1a = ram[0x1A]; if (same == 30) printf("FREEZE at %d 18=%02X 19=%02X pc?\n", fr, ram[0x18], ram[0x19]); }
        if (getenv("CV_BUSYDBG")) { extern int rt_busy_cap_pc, rt_busy_cap_bank, rt_busy_caps; static int lastc; extern uint8_t ram[0x800];
            if (rt_busy_caps != lastc) { printf("CAP fr=%d pc=%04X bank=%d 18=%02X 19=%02X\n", fr, rt_busy_cap_pc, rt_busy_cap_bank, ram[0x18], ram[0x19]); lastc = rt_busy_caps; } }
        if (getenv("CV_HUDDBG")) { extern uint8_t ram[0x800]; extern int rt_split_line(void); extern uint8_t rt_sram_read(uint16_t); printf("H%d 18=%02X 19=%02X split=%d 2E=%02X%02X 607D=%02X\n", fr, ram[0x18], ram[0x19], rt_split_line(), ram[0x2F], ram[0x2E], rt_sram_read(0x607D)); }
        if (getenv("CV_XP")) { extern void xp_debug(int); xp_debug(fr); }
        if (getenv("CV_PEEK") && fr % 10 == 0) { extern uint8_t ram[0x800]; extern uint8_t rt_sram_read(uint16_t);   /* "addr,addr,...": print each 10 frames */
            char tmp[256]; strncpy(tmp, getenv("CV_PEEK"), 255); tmp[255] = 0; printf("K%d", fr);
            for (char *t = strtok(tmp, ","); t; t = strtok(0, ",")) { int ad = (int)strtol(t, 0, 16); printf(" %04X=%02X", ad, ad >= 0x6000 ? rt_sram_read((uint16_t)ad) : ram[ad & 0x7FF]); }
            printf("\n"); }
        if (getenv("CV_OBJ")) { extern uint8_t ram[0x800]; printf("O%d", fr); for (int s2 = 0x14; s2 <= 0x16; s2++) printf(" [%02X t=%02X x=%d y=%d]", s2, ram[0x434+s2], ram[0x38C+s2], ram[0x354+s2]); printf("\n"); }
        if (getenv("CV_POSE")) {
            extern uint8_t ram[0x800];
            printf("P %d st=%02X jmp=%02X f0=%02X f1=%02X f2=%02X x0=%02X y0=%02X x1=%02X y1=%02X x2=%02X y2=%02X flip=%02X wt=%02X lvl=%02X pal=%02X/%02X/%02X a1=%02X a2=%02X\n", fr,
              ram[0x46C], ram[0x488], ram[0x31C], ram[0x31D], ram[0x31E], ram[0x38C], ram[0x354], ram[0x38D], ram[0x355], ram[0x38E], ram[0x356],
              ram[0x450], ram[0x568], ram[0x70], ram[0x338], ram[0x339], ram[0x33A], ram[0x300+1], ram[0x300+2]);
        }
        if (getenv("CV_OAM")) {
            extern const uint8_t *nes_debug_oam(void);
            const uint8_t *o = nes_debug_oam(); int vis = 0, maxl = 0;
            for (int i = 0; i < 64; i++) if (o[i*4] < 0xEF) vis++;
            for (int l = 0; l < 240; l++) { int c = 0; for (int i = 0; i < 64; i++) { int r = l - 1 - o[i*4]; if (r >= 0 && r < 16) c++; } if (c > maxl) maxl = c; }
            printf("%d vis=%d maxline=%d first=%02X%02X%02X%02X\n", fr, vis, maxl, o[0], o[1], o[2], o[3]);
        }
        int16_t buf[4096]; int got;
        while ((got = nes_audio_read(buf, 4096)) > 0) fwrite(buf, 2, (size_t)got, wav);
        if (getenv("CV_SRAMDUMP") && fr % atoi(getenv("CV_SRAMDUMP")) == 0) { extern uint8_t rt_sram_read(uint16_t);
            printf("SR%05d", fr); for (int i = 0x60; i < 0x100; i++) printf(" %02X", rt_sram_read((uint16_t)(0x6000 + i))); printf("\n"); }
        if (getenv("CV_RAMDUMP") && fr % atoi(getenv("CV_RAMDUMP")) == 0) {
            extern uint8_t ram[0x800];
            char p[512]; snprintf(p, sizeof p, "%s/ram%05d.bin", argv[4], fr);
            FILE *rf = fopen(p, "wb"); fwrite(ram, 1, 0x800, rf); fclose(rf);
        }
        if (getenv("CV_NTDUMP")) for (int i = 0; i < ns; i++) if (shots[i] == fr) {
            extern const uint8_t *rt_ntram(void), *rt_chr(void), *rt_pal(void); extern uint32_t rt_rgb(int); extern uint8_t rt_pctrl(void); extern uint8_t ram[0x800];
            char p[512]; snprintf(p, sizeof p, "%s/nt%05d.ppm", argv[4], fr);
            FILE *f2 = fopen(p, "wb"); fprintf(f2, "P6 512 240 255\n");
            const uint8_t *nt = rt_ntram(), *chr = rt_chr(), *pal = rt_pal();
            int ptab = (rt_pctrl() & 0x10) ? 0x1000 : 0;
            for (int y = 0; y < 240; y++) for (int x = 0; x < 512; x++) {
                int n = x >= 256, tx = (x & 255) >> 3, ty = y >> 3;
                uint8_t id = nt[n * 0x400 + ty * 32 + tx], at = nt[n * 0x400 + 0x3C0 + (ty >> 2) * 8 + (tx >> 2)];
                int ps = (at >> (((ty & 2) << 1) | (tx & 2))) & 3;
                int a = ptab + id * 16 + (y & 7); int b = 7 - (x & 7);
                int c = ((chr[a] >> b) & 1) | (((chr[a + 8] >> b) & 1) << 1);
                uint32_t rgb = rt_rgb(c ? pal[ps * 4 + c] : pal[0]);
                int sc = (ram[0x2E] | ram[0x2F] << 8) & 511;
                int inwin = ((x - sc) & 511) < 256;
                if (!inwin) rgb = ((rgb >> 1) & 0x7F7F7F);
                uint8_t px[3] = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb}; fwrite(px, 1, 3, f2);
            }
            fclose(f2);
            printf("NT %d scroll=%d sec35=%d sec36=%d\n", fr, ram[0x2E] | ram[0x2F] << 8, ram[0x35], ram[0x36]);
        }
        for (int i = 0; i < ns; i++) if (shots[i] == fr) {
            char p[512]; snprintf(p, sizeof p, "%s/f%05d.ppm", argv[4], fr); save_ppm(p);
        }
    }
    { extern int xp_transitions; fprintf(stderr, "room changes by players 2-4: %d\n", xp_transitions); }
    fclose(wav);
    { extern int xp_call_failures; if (xp_call_failures) fprintf(stderr, "P3/P4 CALL FAILURES: %d\n", xp_call_failures); extern int xp_scroll_moves; fprintf(stderr, "P3/P4 scroll moves: %d\n", xp_scroll_moves); }
    if (getenv("CV_TRACE_RANGE")) trace_dump();
    if (getenv("CV_SRAMSTAT")) { extern uint32_t sram_stat[0x100][4];
        for (int i = 0; i < 0x100; i++) if (sram_stat[i][0] | sram_stat[i][1] | sram_stat[i][2] | sram_stat[i][3])
            printf("S %04X inR %u inW %u outR %u outW %u\n", 0x6000 + i, sram_stat[i][0], sram_stat[i][1], sram_stat[i][2], sram_stat[i][3]); }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    fprintf(stderr, "%d frames in %.2fs (%.0f fps); interpreter instructions: %llu\n",
            frames, secs, frames / secs, (unsigned long long)nes_interp_count);
    char pp[512]; snprintf(pp, sizeof pp, "%s/profile.txt", argv[4]);
    nes_profile_dump(pp);
    return 0;
}
