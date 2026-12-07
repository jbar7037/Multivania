/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
/* Players 3 and 4, run by the co-op hack's own player-2 code.

   The co-op hack adds player 2 by keeping a copy of all of Simon's variables in
   PRG-RAM ($6006-$607A) and, once per frame, swapping that copy in, running
   Simon's original code as player 2, and swapping it back (bank 8, $80E0,
   called from $CEFA). Players 3 and 4 work the same way: each has its own saved
   copy of player 2's private PRG-RAM. Right after the game finishes player 2's
   frame (hook at $CEFD), we swap player 3's copy into player 2's slot, feed it
   player 3's controller, run $80E0 again, and swap it back; same for player 4.

   So players 3 and 4 have everything player 2 has: Simon's movement and
   stairs, whip and whip upgrades, hearts, subweapons, damage from enemies,
   knockback, lives, death and the hack's respawn timer, and the hack's
   teleport-to-player-1 when the room changes. What they don't touch is shared
   state: the camera still follows players 1 and 2, and the stopwatch, boss and
   mode flags are left alone.

   The game only knows how to draw one extra player, so players 3 and 4 are
   drawn here, from their own saved copies, with the same sprite data. */
#include "cpu.h"
#include "nes.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

int nes_call(uint16_t addr, uint8_t a, uint8_t x, uint8_t y, int use_bank);
const uint8_t *rt_chr(void);
const uint8_t *rt_pal(void);
const uint8_t *rt_prg(void);
uint32_t rt_rgb(int i);
void rt_set_sprite_colour(int index, uint8_t expect, uint8_t value);
int rt_split_line(void);
uint8_t rt_sram_read(uint16_t a);
void rt_sram_write(uint16_t a, uint8_t v);
uint8_t rt_xpad(int i);
extern uint32_t nes_framebuffer[256 * 240];
extern uint8_t ram[0x800];

/* Player 2's private PRG-RAM, found by tracing which bytes only player 2's frame
   routine uses (see the notes in README). Everything else in $6000-$60FF is
   shared hack state. */
static const uint16_t private_ranges[][2] = {
    {0x6006, 0x6017}, {0x601A, 0x601A}, {0x601C, 0x601D}, {0x6020, 0x6022},
    {0x6025, 0x6031}, {0x6033, 0x6033}, {0x603B, 0x603B}, {0x6040, 0x6074},
    {0x6076, 0x6077}, {0x6079, 0x607A},
};
#define NRANGES (sizeof private_ranges / sizeof private_ranges[0])

/* Shared state that player 2's routine writes but players 3/4 must not change. */
static const uint16_t protect_sram[] = {0x6018, 0x6023, 0x6024, 0x6036, 0x6037, 0x60C1, 0x60C2, 0x60C3, 0x60C4};
static const uint8_t protect_zp[] = {0x48, 0xF5, 0xF6, 0xF7, 0xF8};
/* Camera hand-off state: kept only if this player was the one who scrolled the screen. */
static const uint16_t camera_sram[] = {0x601B, 0x601C, 0x601D, 0x601E, 0x601F};
static const uint8_t camera_zp[] = {0x3C, 0x49, 0x4B};

/* Whose turn the hack's player-2 routine is running: -1 = the real player 2, 0.. = players 3.. */
static int cur_turn = -1;

typedef struct {
    int joined;
    uint8_t ctx[0x80];       /* their copy of $6000-$607F (only the private bytes are used) */
    uint8_t prev;            /* last frame's buttons, for "just pressed" */
    uint8_t start_prev;
} xplayer;

/* Players 3-4 normally; players 3-8 in the experimental six- and eight-player modes. */
#define MAXX 6
static xplayer xp[MAXX];
int nes_max_players = 4;                   /* 4, 6 or 8 (Settings ▸ Gameplay) */
static int nx(void) { int n = nes_max_players - 2; return n < 2 ? 2 : n > MAXX ? MAXX : n; }
static int p2_joined, p2_start_prev;      /* player 2 has pressed Start to join (TWO PLAYERS mode) */
/* Player 1 is out of lives and stays down until the next checkpoint. Kept in an unused byte
   of cartridge RAM (nothing in the game or the hack uses $7FE8) so save states keep it. */
#define P1_OUT 0x7FE8
static int p1_out(void) { return rt_sram_read(P1_OUT) != 0; }
static void set_p1_out(int v) { rt_sram_write(P1_OUT, (uint8_t)(v != 0)); }
static unsigned frame_no;
int xp_call_failures, xp_scroll_moves;

/* The game keeps controller bytes in the reverse bit order of the hardware
   (it shifts each bit in from the left): bit 0 = Right ... bit 7 = A. */
static uint8_t game_order(uint8_t b) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) if (b & (1 << i)) r |= (uint8_t)(0x80 >> i);
    return r;
}

static int present(uint8_t dead, uint8_t y) { return !dead && y && y != 0xF4; }
static int any_joined(void);
static int p2_alive_live(void);
static int team_has_lives(void);
static int first_extra_alive(void);

static void swap_ctx(xplayer *p) {
    for (unsigned r = 0; r < NRANGES; r++)
        for (uint16_t a = private_ranges[r][0]; a <= private_ranges[r][1]; a++) {
            uint8_t live = rt_sram_read(a);
            rt_sram_write(a, p->ctx[a - 0x6000]);
            p->ctx[a - 0x6000] = live;
        }
}

static int two_player_mode(void) { return !(rt_sram_read(0x607D) | rt_sram_read(0x60B9)); }
static int coop_active(void) {
    /* ONE PLAYER mode (or the hack's player 2 disabled): the player-2 machinery is off */
    return !(rt_sram_read(0x607D) | rt_sram_read(0x60B9)) && ram[0x18] == 0x05;
}

/* New players start as a copy of player 2, standing on player 1, with fresh stats. */
static void spawn(xplayer *p) {
    for (int a = 0; a < 0x80; a++) p->ctx[a] = rt_sram_read((uint16_t)(0x6000 + a));
    #define C(a) p->ctx[(a) - 0x6000]
    C(0x6025) = 0; C(0x6026) = 0; C(0x6027) = 0;             /* alive, no respawn countdown */
    C(0x6033) = 0;                                           /* not out of lives */
    C(0x6028) = 3;                                           /* lives */
    C(0x600C) = 0x40;                                        /* health ($45): 64 = full, 4 per bar cell */
    C(0x600D) = 0; C(0x600F) = 0x40;                         /* not stunned, briefly invulnerable */
    C(0x6077) = 5; C(0x6079) = 0; C(0x6076) = 0; C(0x607A) = 0;   /* hearts, subweapon, whip, multiplier */
    C(0x6040) = ram[0x31C]; C(0x6041) = 0; C(0x6042) = 0;   /* body frame, no whip pieces */
    C(0x6043) = 0;
    C(0x6046) = ram[0x354]; C(0x6049) = ram[0x38C];          /* on screen where player 1 is */
    C(0x6009) = ram[0x3F]; C(0x600A) = ram[0x40]; C(0x600B) = ram[0x41];
    C(0x604F) = ram[0x450];
    C(0x6052) = 0;                                           /* state: standing */
    C(0x6055) = 0;
    C(0x6015) = ram[0x2E]; C(0x6016) = ram[0x2F];            /* scroll at this player's last update */
    C(0x602B) = ram[0x28]; C(0x602C) = ram[0x46];            /* current stage / floor */
    #undef C
}

/* Keep a player's screen x inside the screen when the camera has moved past them,
   using their world x (screen x is 8 bits and would wrap around). dx/wx = the
   addresses of their screen x and world x low/high, in RAM or a saved copy. */
/* dragged_on_stairs[0..1] = players 3/4, [2] = player 2: set when the camera dragged
   them sideways while they were on a staircase. Their climb no longer follows the real
   stairs, so reaching the top or bottom of the screen must not count as taking the
   stairs to another area (that loaded floors the stage doesn't have). */
static uint8_t dragged_on_stairs[MAXX + 1];
#define DRAG_P2 MAXX
static int keep_on_screen(uint8_t *sx, uint8_t *wlo, uint8_t *whi) {
    int cam = ram[0x2E] | ram[0x2F] << 8;
    int world = *wlo | *whi << 8;
    int x = world - cam;
    int nx = x < 8 ? 8 : x > 0xF7 ? 0xF7 : x;
    if (nx == x && *sx == (uint8_t)x) return 0;
    if (nx != x) { world += nx - x; *wlo = (uint8_t)world; *whi = (uint8_t)(world >> 8); }
    *sx = (uint8_t)nx;
    return nx != x;
}

/* Called by the recompiled code at $CEFD, just after the game ran player 2's frame. */
void xp_after_p2(void) {
    if (!coop_active()) return;
    if (ram[0x19] != 0x06) return;      /* room transitions (stairs, doors): the screen is being rebuilt, players wait */
    if (rt_sram_read(0x6052) != 0x04) dragged_on_stairs[DRAG_P2] = 0;
    for (int i = 0; i < nx(); i++) if (xp[i].ctx[0x52] != 0x04) dragged_on_stairs[i] = 0;
    if (any_joined() && p2_alive_live()) {
        uint8_t sx = rt_sram_read(0x6049), lo = rt_sram_read(0x600A), hi = rt_sram_read(0x600B);
        if (keep_on_screen(&sx, &lo, &hi) && rt_sram_read(0x6052) == 0x04) dragged_on_stairs[DRAG_P2] = 1;
        rt_sram_write(0x6049, sx); rt_sram_write(0x600A, lo); rt_sram_write(0x600B, hi);
    }
    for (int i = 0; i < nx(); i++) {
        xplayer *p = &xp[i];
        if (!p->joined) continue;
        uint8_t btn = game_order(rt_xpad(i));
        uint8_t pressed = (uint8_t)(btn & ~p->prev);
        p->prev = btn;

        uint8_t zp[sizeof protect_zp], sr[sizeof protect_sram / sizeof protect_sram[0]];
        for (unsigned k = 0; k < sizeof protect_zp; k++) zp[k] = ram[protect_zp[k]];
        for (unsigned k = 0; k < sizeof sr; k++) sr[k] = rt_sram_read(protect_sram[k]);

        uint8_t cz[sizeof camera_zp], cs[sizeof camera_sram / sizeof camera_sram[0]];
        for (unsigned k = 0; k < sizeof camera_zp; k++) cz[k] = ram[camera_zp[k]];
        for (unsigned k = 0; k < sizeof cs; k++) cs[k] = rt_sram_read(camera_sram[k]);
        uint8_t pushed_before = rt_sram_read(0x601B);

        swap_ctx(p);
        ram[0xF6] = pressed; ram[0xF8] = btn;     /* player 2's controller bytes */
        cur_turn = i;
        if (nes_call(0x80E0, 0, 0, 0, 8) < 0) xp_call_failures++;
        cur_turn = -1;
        swap_ctx(p);

        if (present(p->ctx[0x25], p->ctx[0x46]) && keep_on_screen(&p->ctx[0x49], &p->ctx[0x0A], &p->ctx[0x0B])
            && p->ctx[0x52] == 0x04) dragged_on_stairs[i] = 1;
        if (!(pushed_before == 0 && rt_sram_read(0x601B) != 0)) {
            /* this player didn't scroll the screen: leave the camera exactly as it was */
            for (unsigned k = 0; k < sizeof camera_zp; k++) ram[camera_zp[k]] = cz[k];
            for (unsigned k = 0; k < sizeof cs; k++) rt_sram_write(camera_sram[k], cs[k]);
        } else xp_scroll_moves++;

        for (unsigned k = 0; k < sizeof protect_zp; k++) ram[protect_zp[k]] = zp[k];
        for (unsigned k = 0; k < sizeof sr; k++) rt_sram_write(protect_sram[k], sr[k]);
    }
}

/* Hooked at $BE04/$BE22 (banks 5 and 6), where the hack decides whether an
   enemy in slot X chases player 1 or player 2. We pick the nearest living
   player of all four (by horizontal distance, as the hack does) and continue
   exactly as the hack's own "chase player 2" path does, with that player's
   position. Returns 1 when it has set pc to where execution continues. */
int xp_target(void) {
    if (!coop_active() || !any_joined()) return 0;   /* untouched hack behaviour until players 3+ join */
    int ex = ram[0x38C + X];
    int best = -1, bestd = 1 << 30, bx = 0, by = 0;
    /* candidates: 0 = player 1, 1 = player 2, 2.. = players 3.. */
    int px[MAXX + 2], py[MAXX + 2], ok[MAXX + 2];
    px[0] = ram[0x38C]; py[0] = ram[0x354]; ok[0] = ram[0x46C] != 0x08 && py[0] && py[0] != 0xF4;
    px[1] = rt_sram_read(0x6049); py[1] = rt_sram_read(0x6046); ok[1] = present(rt_sram_read(0x6025), (uint8_t)py[1]);
    for (int i = 0; i < MAXX; i++) {
        const uint8_t *c = xp[i].ctx;
        px[2 + i] = c[0x49]; py[2 + i] = c[0x46]; ok[2 + i] = xp[i].joined && present(c[0x25], c[0x46]);
    }
    for (int k = 0; k < MAXX + 2; k++) {
        if (!ok[k]) continue;
        int d = abs(px[k] - ex);
        if (d < bestd) { bestd = d; best = k; bx = px[k]; by = py[k]; }
    }
    if (best <= 0) { pc = 0xBE0C; return 1; }          /* chase player 1 (or nobody else is around) */
    if (ram[0x560]) { pc = 0xBE0C; return 1; }         /* the hack's own exception: stay on player 1 */
    /* same as the hack at $BE2F: borrow the target's position as "Simon's" for this enemy's AI */
    ram[0x38C] = (uint8_t)bx;
    ram[0x354] = (uint8_t)by;
    rt_sram_write(0x6038, (uint8_t)by);
    pc = 0xBE3E;
    return 1;
}

/* ------------------------------------------------------------------ four-player rules */
static int any_joined(void) { for (int i = 0; i < nx(); i++) if (xp[i].joined) return 1; return 0; }
static int extra_alive(int k) {
    const uint8_t *c = xp[k].ctx;
    return k < nx() && xp[k].joined && present(c[0x25], c[0x46]);
}
static int p2_alive_live(void) { return present(rt_sram_read(0x6025), rt_sram_read(0x6046)); }
/* the first of players 3-8 still up, or -1 (was only players 3 and 4: in the six- and
   eight-player modes, players 5-8 alone couldn't keep the game going) */
static int first_extra_alive(void) { for (int k = 0; k < nx(); k++) if (extra_alive(k)) return k; return -1; }


/* Screen x of every other living player, from the point of view of the player whose
   turn it is (cur_turn), while the hack's player-2 routine is running. During that
   routine player 1's state is swapped into player 2's PRG-RAM. */
static int others_during_turn(int *xs) {
    int n = 0;
    if (!rt_sram_read(0x60BB) && present(0, rt_sram_read(0x6046))) xs[n++] = rt_sram_read(0x6049);   /* player 1 */
    if (cur_turn >= 0) {                                   /* real player 2's state sits in this player's copy */
        const uint8_t *c = xp[cur_turn].ctx;
        if (present(c[0x25], c[0x46])) xs[n++] = c[0x49];
    }
    for (int k = 0; k < nx(); k++) if (k != cur_turn && extra_alive(k)) xs[n++] = xp[k].ctx[0x49];
    return n;
}

/* bank 8 $802C: before player 1 moves. The hack locks scrolling if player 1 pushes
   toward a screen edge while player 2 stands at the opposite edge; now any player. */
int xp_hook_p1_camera(void) {
    if (!any_joined()) return 0;
    if (!(ram[0x18] == 0x05 && ram[0x19] == 0x06)) { pc = 0x8080; return 1; }
    /* Player 1 on stairs is never held back: stair climbing isn't stopped at the screen
       edge, so a held camera would let him walk off the screen and wrap around. The
       others get dragged along instead (see keep_on_screen). */
    if (ram[0x46C] == 0x04) { pc = 0x8070; return 1; }      /* $8070 clears the sticky "camera held" bit */
    int xs[8], n = 0;
    if (p2_alive_live()) xs[n++] = rt_sram_read(0x6049);
    for (int k = 0; k < nx(); k++) if (extra_alive(k)) xs[n++] = xp[k].ctx[0x49];
    if (!n) { pc = 0x8080; return 1; }
    int dir = ram[0xF7] & 0x0F, p1x = ram[0x38C], edge = 0;
    if (dir == 1) {
        for (int k = 0; k < n; k++) if (xs[k] < 0x0B) edge = 1;
        pc = edge ? 0x8077 : p1x >= 0x80 ? 0x8070 : 0x8080;
    } else if (dir == 2) {
        for (int k = 0; k < n; k++) if (xs[k] >= 0xEE) edge = 1;
        pc = edge ? 0x8077 : p1x < 0x81 ? 0x8070 : 0x8080;
    } else pc = 0x8080;
    return 1;
}

/* bank 8 $85A5: may the player whose turn it is (2, 3 or 4) scroll the screen?
   Not if someone already scrolled it this frame, nor away from anyone at an edge. */
int xp_hook_scroll_ok(void) {
    if (!any_joined()) return 0;
    if (rt_sram_read(0x601B)) { pc = 0x85DC; return 1; }
    /* Player 1 on a staircase (state 04): moving the camera under him can carry him off
       the top of the screen into a room that doesn't exist, so nobody else may scroll. */
    if (!rt_sram_read(0x60BB) && rt_sram_read(0x6052) == 0x04) { pc = 0x85DC; return 1; }
    int xs[8], n = others_during_turn(xs), edge = 0;
    int dir = ram[0xF7] & 0x0F, me = ram[0x38C];
    if (dir == 1) {
        for (int k = 0; k < n; k++) if (xs[k] < 0x0B) edge = 1;
        pc = edge ? 0x85DC : me >= 0x80 ? 0x85CF : 0x85D5;
    } else if (dir == 2) {
        for (int k = 0; k < n; k++) if (xs[k] >= 0xEE) edge = 1;
        pc = edge ? 0x85DC : me < 0x81 ? 0x85CF : 0x85D5;
    } else pc = 0x85DC;
    return 1;
}

/* bank 8 $8214: player 1 is down. The hack keeps an invisible player 1 on player 2
   and respawns him there, or sends everyone to the checkpoint if player 2 is down
   too. If player 2 is down but any of players 3-8 is up, run the same logic with that
   player standing in for player 2. */
int xp_hook_leader(void) {
    /* With nobody up, the hack adds a life to player 1 and runs the game's own death, which
       takes it back off: so it always restarts from the checkpoint. If the whole team is
       out of lives, leave it nothing to take: that death is then a game over. */
    if (p1_out() && !team_has_lives() && !p2_alive_live() && first_extra_alive() < 0) ram[0x2A] = 0;
    if (!any_joined() || p2_alive_live()) return 0;
    int k = first_extra_alive();                           /* any of players 3-8 */
    if (k < 0) return 0;                                   /* nobody left: the hack's checkpoint restart */
    swap_ctx(&xp[k]);
    nes_call(0x8214, A, X, Y, 8);
    swap_ctx(&xp[k]);
    pc = 0x8080;                                           /* an RTS: return to the hack's caller */
    return 1;
}

/* bank 8 $82A5: the hack brings player 1 back: his respawn countdown ran out, or the area
   changed (stairs, a door) while he was down. While he is out of lives he stays out until
   the next checkpoint: note the new area, and carry on following whoever is up, invisible
   ($8281: the hack's own "follow" path). */
int xp_hook_p1_revive(void) {
    if (!p1_out()) return 0;
    rt_sram_write(0x60BE, ram[0x28]); rt_sram_write(0x60BF, ram[0x46]);
    pc = 0x8281;
    return 1;
}

/* bank 8 $83FB: players 2-4 respawn on player 1, so they wait while he is down. */
int xp_hook_respawn_wait(void) {
    if (!any_joined()) return 0;
    if (rt_sram_read(0x60BB) && !p1_out()) { pc = 0x83F5; return 1; }   /* player 1 out: don't wait for him */
    return 0;
}

/* Does anyone on the team still have lives (up, or down and waiting to respawn)? */
static int team_has_lives(void) {
    if (two_player_mode() && p2_joined && !rt_sram_read(0x6033)) return 1;
    for (int k = 0; k < nx(); k++) if (xp[k].joined && !xp[k].ctx[0x33]) return 1;
    return 0;
}

/* bank 6 $BAA7: player 1 just died. The hack carries on (player 1 waits to respawn)
   only while player 2 is up and player 1 has a spare life; otherwise it restarts from
   the checkpoint or ends the game. Now, with any teammate in:
   - while anyone else is up, the game carries on. With a spare life player 1 respawns
     as usual; on his last life he is out, and stays down until the next checkpoint,
     where he comes back with his lives;
   - if nobody else is up, everyone goes back to the checkpoint, as long as somebody
     still has lives. The game ends only when the whole team is out.
   Nobody takes anyone else's lives. */
int xp_hook_p1_death(void) {
    if (!(any_joined() || p2_joined) || !two_player_mode()) return 0;
    if (!(ram[0x42] | ram[0x43])) return 0;                /* time ran out: the hack's rules */
    int last = ram[0x2A] < 2;
    if (!p2_alive_live() && first_extra_alive() < 0) {      /* nobody else up: the hack's restart */
        if (last && team_has_lives()) { set_p1_out(1); ram[0x2A] = 2; }   /* ... not a game over */
        return 0;
    }
    if (last) set_p1_out(1); else ram[0x2A]--;
    rt_sram_write(0x60BB, 1);
    pc = 0xCC3D;
    return 1;
}

/* bank 8 $852B: player 2's move just started a room change (stairs to another area, a
   door). The hack undoes it (only player 1 may change rooms). Instead, let it happen and
   put player 1 where player 2 is, in the same stance, so the game carries on with the
   room change exactly as if player 1 had done it; everyone joins him in the new room as
   usual. Players 3 and 4 run this same routine. Each keeps their own health, hearts,
   whip, subweapon and controller. Here player 2 (or 3/4) is in Simon's RAM and player 1
   in player 2's PRG-RAM copy, so writing that copy moves player 1. */
int xp_transitions;
/* A player's stance: where Simon's RAM keeps it, and where a player-2 style copy keeps it */
static const uint16_t stance_live[] = { 0x31C, 0x354, 0x38C, 0x3A8, 0x450, 0x46C, 0x488, 0x4A4, 0x4C0, 0x4DC,
                                         0x4F8, 0x514, 0x530, 0x54C, 0x568, 0x584,
                                         0x31D, 0x31E, 0x339, 0x33A, 0x355, 0x356, 0x38D, 0x38E, 0x451, 0x452,
                                         0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x47, 0x142, 0x143, 0x159, 0x370 };
static const uint16_t stance_copy[] = { 0x6040, 0x6046, 0x6049, 0x604C, 0x604F, 0x6052, 0x6055, 0x6058, 0x605B, 0x605E,
                                         0x6061, 0x6064, 0x6067, 0x606A, 0x606D, 0x6070,
                                         0x6041, 0x6042, 0x6044, 0x6045, 0x6047, 0x6048, 0x604A, 0x604B, 0x6050, 0x6051,
                                         0x6007, 0x6008, 0x6009, 0x600A, 0x600B, 0x600D, 0x6010, 0x6011, 0x6012, 0x6013 };
static int p1_up(void);
static int p1_leads_or_out(void);
int xp_hook_p2_transition(void) {
    if (p1_leads_or_out()) {                                           /* player 1 is up (a downed one follows anyway) */
        for (unsigned k = 0; k < sizeof stance_live / sizeof stance_live[0]; k++) rt_sram_write(stance_copy[k], ram[stance_live[k]]);
        xp_transitions++;
        pc = 0x854F;                                         /* keep the new game state */
        return 1;
    }
    return 0;                                                /* player 1 down: the hack's rule */
}

/* bank 6 $BBC1 / $BBE8: the hack's checks for a door at the end of the room and for
   leaving the screen up or down stairs skip player 2 (BIT $6024 / BMI). Run the real
   checks for players 2-4 too; the room change that follows is handed to player 1 above. */
static int p1_up(void) { return !rt_sram_read(0x60BB) && ram[0x46C] != 0x08; }
/* ... or out of lives: then nobody would be able to take stairs or doors until the next
   checkpoint, and a teammate walking off the screen at a staircase would die */
static int p1_leads_or_out(void) { return p1_up() || (p1_out() && rt_sram_read(0x60BB)); }
/* While player 1 is out, a teammate reaching the door doesn't open it. The door check is
   run as a test (and everything it changed put back): if this player is at the door,
   player 1 comes back on them at the end of the frame (door_revive), and on the next
   frame his own door check opens it, exactly like a door in normal co-op. */
extern uint8_t nes_call_carry;
static int door_pending = -2;                              /* -2: none, -1: player 2, 0-5: players 3-8 */
int xp_hook_door(void) {
    if (!(rt_sram_read(0x6024) & 0x80) || !p1_leads_or_out()) return 0;
    if (p1_out() && rt_sram_read(0x60BB)) {
        static uint8_t keep_ram[0x800], keep_sram[0x100];
        memcpy(keep_ram, ram, sizeof keep_ram);
        for (int a = 0; a < 0x100; a++) keep_sram[a] = rt_sram_read((uint16_t)(0x6000 + a));
        nes_call(0xBBC6, A, X, Y, 6);                      /* the real door check */
        int at_door = nes_call_carry;
        memcpy(ram, keep_ram, sizeof keep_ram);
        for (int a = 0; a < 0x100; a++) rt_sram_write((uint16_t)(0x6000 + a), keep_sram[a]);
        if (at_door && ram[0x18] == 0x05 && door_pending == -2) door_pending = cur_turn;
        cyc += 6; pc = 0xBBE6;                             /* CLC / RTS: no door for this player */
        return 1;
    }
    cyc += 6; pc = 0xBBC6; return 1;
}
int xp_hook_stairs_exit(void) {
    if (!(rt_sram_read(0x6024) & 0x80) || !p1_leads_or_out()) return 0;
    if (dragged_on_stairs[cur_turn >= 0 ? cur_turn : DRAG_P2]) return 0;   /* off the real stairs: the hack's rule (back to player 1) */
    cyc += 6; pc = 0xBBED; return 1;
}

/* banks 5/6 $BE66: candle about to drop hearts instead of a whip upgrade. */
static int can_upgrade(int hearts, int whip) {
    if (hearts >= 8) return whip < 2;
    if (hearts >= 4) return whip < 1;
    return 0;
}
int xp_hook_whip_drop(void) {
    if (!any_joined() || ram[0x72]) return 0;
    for (int k = 0; k < nx(); k++)
        if (extra_alive(k) && can_upgrade(xp[k].ctx[0x77], xp[k].ctx[0x76])) { pc = 0xBE69; return 1; }
    return 0;
}

/* banks 5/6 $BE7B: players 1 and 2 already hold this subweapon (in A); drop it anyway
   if player 3 or 4 doesn't. */
int xp_hook_sub_drop(void) {
    if (!any_joined()) return 0;
    for (int k = 0; k < nx(); k++)
        if (xp[k].joined && !xp[k].ctx[0x33] && xp[k].ctx[0x79] != A) { pc = 0xBE7E; return 1; }
    return 0;
}

/* ------------------------------------------------------------------ drawing */
static uint8_t rom_byte(uint16_t a) {
    if (a < 0x6000) return ram[a & 0x7FF];
    if (a < 0x8000) return rt_sram_read(a);
    if (a >= 0xC000) return prg_fixed[a - 0xC000];
    return rt_prg()[a - 0x8000];                  /* bank 0 holds the sprite tables */
}

/* ------------------------------------------------------------------ player colours
   Each colour is Simon's clothes colour and the dark colour of his hair and outline
   (his sprite palette is clothes $27, skin $37, dark $07). The HUD draws that player's
   label and health bar in the clothes colour. */
static const struct { const char *name; uint8_t main, dark; } colours[] = {
    {"Classic", 0x27, 0x07}, {"Red", 0x16, 0x06}, {"Crimson", 0x06, 0x0F}, {"Sunset", 0x26, 0x06},
    {"Gold", 0x28, 0x08}, {"Lime", 0x29, 0x09}, {"Green", 0x2A, 0x07}, {"Forest", 0x1A, 0x0A},
    {"Teal", 0x2B, 0x0B}, {"Cyan", 0x2C, 0x0C}, {"Blue", 0x21, 0x01}, {"Navy", 0x12, 0x02},
    {"Indigo", 0x13, 0x03}, {"Purple", 0x24, 0x04}, {"Pink", 0x25, 0x05}, {"Magenta", 0x14, 0x04},
    {"Brown", 0x17, 0x07}, {"Silver", 0x3D, 0x0F}, {"White", 0x30, 0x00}, {"Shadow", 0x2D, 0x0F},
};
const int nes_colour_count = sizeof colours / sizeof colours[0];
const char *const nes_colour_names[] = {
    "Classic", "Red", "Crimson", "Sunset", "Gold", "Lime", "Green", "Forest", "Teal", "Cyan",
    "Blue", "Navy", "Indigo", "Purple", "Pink", "Magenta", "Brown", "Silver", "White", "Shadow",
};
int nes_player_colour[8] = {0, 6, 10, 13, 4, 1, 9, 14};   /* classic, green, blue, purple, gold, red, cyan, pink */
static int colour_of(int player) {
    int c = nes_player_colour[player & 7];
    return c >= 0 && c < nes_colour_count ? c : 0;
}
static uint8_t main_colour(int player) { return colours[colour_of(player)].main; }
uint32_t nes_colour_rgb(int c) { return rt_rgb(colours[c >= 0 && c < nes_colour_count ? c : 0].main) & 0xFFFFFF; }

/* players 1 and 2 are drawn by the game in sprite palettes 0 and 1 */
static void apply_player_colours(int two_player) {
    rt_set_sprite_colour(0x11, 0x27, main_colour(0));
    rt_set_sprite_colour(0x13, 0x07, colours[colour_of(0)].dark);
    rt_set_sprite_colour(0x15, 0x2A, two_player ? main_colour(1) : 0xFF);
    rt_set_sprite_colour(0x17, 0x07, two_player ? colours[colour_of(1)].dark : 0xFF);
}

static int clip_top, recolor_on, tint = -1, body_player = -1, mask_player;
extern uint8_t rt_player_mask[240 * 256], rt_player_rows[240];
int nes_outline_players = 1;                    /* outline players where they blend into the background */

static uint32_t recolor(uint8_t c) {
    uint8_t hue = c & 0x0F;
    if (recolor_on && tint >= 0 && hue >= 1 && hue <= 12) return rt_rgb(tint);
    return rt_rgb(c);
}

static void draw_tile16(int sx, int sy, uint8_t tile, uint8_t attr) {
    const uint8_t *chr = rt_chr(), *pal = rt_pal();
    uint16_t base = (uint16_t)(((tile & 1) ? 0x1000 : 0) + (tile & 0xFE) * 16);
    int hflip = attr & 0x40, vflip = attr & 0x80, p = attr & 3;
    for (int r = 0; r < 16; r++) {
        int yy = sy + r;
        if (yy < clip_top || yy >= 240) continue;
        int row = vflip ? 15 - r : r;
        uint16_t a = (uint16_t)(base + (row >= 8 ? 16 : 0) + (row & 7));
        uint8_t lo = chr[a], hi = chr[a + 8];
        for (int b = 0; b < 8; b++) {
            int xx = sx + b;
            if (xx < 0 || xx > 255) continue;
            int bit = hflip ? b : 7 - b;
            int c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
            if (!c) continue;
            uint8_t col = pal[0x10 + p * 4 + c] & 0x3F;
            if (body_player >= 0 && c != 2)            /* players 3/4: clothes and dark colours */
                col = c == 1 ? main_colour(body_player) : colours[colour_of(body_player)].dark;
            nes_framebuffer[yy * 256 + xx] = recolor(col);
            if (mask_player) { rt_player_mask[yy * 256 + xx] = (uint8_t)mask_player; rt_player_rows[yy] = 1; }
        }
    }
}

/* Mirrors the game's object drawer (bank 0, $80D6). pal_override = the object's palette byte. */
static void draw_frame(uint8_t frame, int ox, int oy, int flip, uint8_t pal_override) {
    uint16_t tab = (frame & 0x80) ? 0x90BE : 0x8FBE;
    uint8_t i2 = (uint8_t)(frame << 1);
    uint16_t ptr = (uint16_t)(rom_byte((uint16_t)(tab + i2)) | rom_byte((uint16_t)(tab + i2 + 1)) << 8);
    uint16_t ret_ptr = 0; int ret_y = 0;
    int count = rom_byte(ptr);
    if (!count) return;
    int y = 1, last_attr = 0, guard = 0;
    while (count > 0 && guard++ < 64) {
        uint8_t b = rom_byte((uint16_t)(ptr + y));
        if (b == 0x80) {
            ret_ptr = ptr; ret_y = y + 3;
            ptr = (uint16_t)(rom_byte((uint16_t)(ptr + y + 1)) | rom_byte((uint16_t)(ptr + y + 2)) << 8);
            y = 0; continue;
        }
        if (b == 0x81) { ptr = ret_ptr; y = ret_y; continue; }
        y++;
        int yoff = (int8_t)b >> 1, reuse = b & 1;
        uint8_t tile = rom_byte((uint16_t)(ptr + y)), attr;
        if (reuse) attr = (uint8_t)last_attr;
        else {
            y++;
            attr = rom_byte((uint16_t)(ptr + y));
            if (pal_override) attr = (uint8_t)((attr & 0xDC) | pal_override);
            if (flip) attr ^= 0x40;
            last_attr = attr;
        }
        y++;
        int xb = (int8_t)rom_byte((uint16_t)(ptr + y));
        int xoff = flip ? -(xb + 8) : xb;
        draw_tile16(ox + xoff, oy + yoff + 1, tile, attr);
        y++;
        count--;
    }
}

/* whip piece placed relative to its player with 8-bit screen x: did it wrap past an edge? */
static int whip_wrapped(int x0, int xi) {
    int d = (int8_t)(uint8_t)(xi - x0);
    return x0 + d < 0 || x0 + d > 255;
}

/* Same three pieces the game draws for player 2 (bank 0, $BB40): body, then two whip pieces. */
static void draw_player(const xplayer *p, int idx) {
    #define C(a) p->ctx[(a) - 0x6000]

    for (int k = 0; k < 3; k++) {
        uint8_t frame = C(0x6040 + k);
        if (!frame) continue;
        uint8_t y = C(0x6046 + k);
        if (y == 0xF4) continue;                   /* parked off screen */
        if (k && whip_wrapped(C(0x6049), C(0x6049 + k))) continue;   /* wrapped past a screen edge */
        uint8_t pal = C(0x6043 + k);
        body_player = k == 0 ? 2 + idx : -1;       /* the whip keeps its own colours */
        mask_player = 3 + idx;
        draw_frame(frame, C(0x6049 + k), y, C(0x604F + k), k == 0 ? 0 : pal);
    }
    body_player = -1; mask_player = 0;
    #undef C
}

/* ------------------------------------------------------------------ HUD along the bottom edge
   Drawn with the game's own status-bar graphics: its font (letters $E0+, digits
   $D0+, '-' $DD, heart $DC), health-bar cells ($DA full, $F0 half, $DB empty) and
   the subweapon icon sprites, in the status bar's own palettes. Each extra player
   gets half the width, two tile rows:
       P3-03 [health bar ]  [icon]
             ♥-05 II        [icon]                                               */
uint16_t rt_hud_bgtab(void);
const uint8_t *rt_ntram(void);

/* palette the status bar uses at (row, col) of nametable 0 */
static int hud_palette(int row, int col) {
    const uint8_t *nt = rt_ntram();
    uint8_t at = nt[0x3C0 + (row >> 2) * 8 + (col >> 2)];
    return (at >> (((row & 2) << 1) | (col & 2))) & 3;
}

static void hud_fill(int x, int y, int w, int h) {
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) {
            int xx = x + c, yy = y + r;
            if (xx >= 0 && xx < 256 && yy >= 0 && yy < 240) nes_framebuffer[yy * 256 + xx] = rt_rgb(0x0F);
        }
}

static void hud_tile(int x, int y, uint8_t tile, int palsel, int tinted) {
    const uint8_t *chr = rt_chr(), *pal = rt_pal();
    uint16_t base = (uint16_t)(rt_hud_bgtab() + tile * 16);
    recolor_on = tinted;
    for (int r = 0; r < 8; r++) {
        uint8_t lo = chr[base + r], hi = chr[base + r + 8];
        for (int b = 0; b < 8; b++) {
            int c = ((lo >> (7 - b)) & 1) | (((hi >> (7 - b)) & 1) << 1);
            int xx = x + b, yy = y + r;
            if (!c || xx < 0 || xx > 255 || yy > 239) continue;
            nes_framebuffer[yy * 256 + xx] = recolor(pal[palsel * 4 + c] & 0x3F);
        }
    }
    recolor_on = 0;
}

static uint8_t font_tile(char c) {
    if (c >= 'A' && c <= 'Z') return (uint8_t)(0xE0 + (c - 'A'));
    if (c >= '0' && c <= '9') return (uint8_t)(0xD0 + (c - '0'));
    if (c == '-') return 0xDD;
    if (c == '@') return 0xDC;          /* heart */
    return 0x00;                        /* blank */
}
static void hud_text(int x, int y, const char *s, int palsel, int tinted) {
    for (; *s; s++, x += 8) if (*s != ' ') hud_tile(x, y, font_tile(*s), palsel, tinted);
}

/* subweapon id ($015B) -> the two 8x16 icon sprites and attributes the status bar uses */
static int sub_icon(uint8_t id, uint8_t *t0, uint8_t *t1, uint8_t *attr) {
    switch (id) {
    case 0x08: *t0 = 0xBD; *t1 = 0xBB; *attr = 0xC2; return 1;   /* drawn flipped by the game */
    case 0x09: *t0 = 0x52; *t1 = 0x54; *attr = 0x02; return 1;
    case 0x0A: *t0 = 0xAD; *t1 = 0xAF; *attr = 0x02; return 1;
    case 0x0B: *t0 = 0xA1; *t1 = 0xA3; *attr = 0x02; return 1;
    case 0x0C: *t0 = 0xB7; *t1 = 0xB9; *attr = 0x03; return 1;
    case 0x0D: *t0 = 0xB7; *t1 = 0xB9; *attr = 0x01; return 1;
    case 0x0E: *t0 = 0xB1; *t1 = 0xB3; *attr = 0x03; return 1;
    case 0x0F: *t0 = 0x89; *t1 = 0x8B; *attr = 0x02; return 1;
    }
    return 0;
}

static void two_digits(char *out, int v) {
    if (v < 0) v = 0;
    if (v > 99) v = 99;
    out[0] = (char)('0' + v / 10); out[1] = (char)('0' + v % 10); out[2] = 0;
}

static int hint_frames, last_stage = -1;

/* one player's HUD block, 128 pixels wide: "Pn-ll" and a health bar on the first row,
   hearts and double/triple shot (or the respawn countdown) on the second, the
   subweapon icon at the right spanning both. The same for all four players. */
typedef struct {
    int number, hue, lives, hp, hearts, mul, sub;
    int down, out, wait_frames;       /* down: waiting to respawn; out: out of lives */
} hud_info;

static void draw_band(int x, int y0, const hud_info *h) {
    int pal_text = hud_palette(3, 0), pal_bar = hud_palette(3, 7), pal_heart = hud_palette(3, 21);
    int y1 = y0 + 8;
    char buf[16];
    tint = h->hue;
    snprintf(buf, sizeof buf, "P%d-", h->number);
    two_digits(buf + 3, h->lives);
    hud_text(x, y0, buf, pal_bar, 1);
    int halves = (h->hp + 3) / 4;                  /* 64 health = 16 half cells = 8 tiles */
    if (h->down) halves = 0;
    for (int t = 0; t < 8; t++) {
        int k = halves - t * 2;
        hud_tile(x + 40 + t * 8, y0, k >= 2 ? 0xDA : k == 1 ? 0xF0 : 0xDB, pal_bar, 1);
    }
    if (h->down) {
        if (h->out) hud_text(x, y1, "GAME OVER", pal_text, 0);
        else {
            strcpy(buf, "WAIT "); two_digits(buf + 5, h->wait_frames / 60 + 1);
            hud_text(x + 40, y1, buf, pal_text, 0);
        }
        return;
    }
    buf[0] = '-'; two_digits(buf + 1, h->hearts);
    hud_tile(x + 40, y1, 0xDC, pal_heart, 0);
    hud_text(x + 48, y1, buf, pal_text, 0);
    if (h->mul == 1) hud_text(x + 80, y1, "II", pal_text, 0);
    else if (h->mul >= 2) hud_text(x + 80, y1, "III", pal_text, 0);
    uint8_t t0, t1, attr;
    if (sub_icon((uint8_t)h->sub, &t0, &t1, &attr)) {
        int save_clip = clip_top; clip_top = 0;
        recolor_on = 0;
        draw_tile16(x + 106, y0 - 1, t0, attr);         /* same order and flips as the game's own status bar */
        draw_tile16(x + 114, y0 - 1, t1, attr);
        clip_top = save_clip;
    }
}

/* The compact block for six and eight players, 64 pixels wide:
       P5-3 [bar]             player, lives, a 3-cell health bar
       ♥05 II                 hearts and double/triple shot (or WAIT nn / START) */
static void draw_compact(int x, int y0, const hud_info *h) {
    int pal_text = hud_palette(3, 0), pal_bar = hud_palette(3, 7), pal_heart = hud_palette(3, 21);
    int y1 = y0 + 8;
    char buf[16];
    tint = h->hue;
    snprintf(buf, sizeof buf, "P%d-%d", h->number, h->lives > 9 ? 9 : h->lives < 0 ? 0 : h->lives);
    hud_text(x, y0, buf, pal_bar, 1);
    int halves = h->down ? 0 : (h->hp * 6 + 63) / 64;        /* 64 health = 6 half cells */
    if (halves > 6) halves = 6;
    for (int t = 0; t < 3; t++) {
        int k = halves - t * 2;
        hud_tile(x + 32 + t * 8, y0, k >= 2 ? 0xDA : k == 1 ? 0xF0 : 0xDB, pal_bar, 1);
    }
    if (h->down) {
        if (h->out) hud_text(x, y1, "OUT", pal_text, 0);
        else { strcpy(buf, "WAIT"); two_digits(buf + 4, h->wait_frames / 60 + 1); hud_text(x, y1, buf, pal_text, 0); }
        return;
    }
    hud_tile(x, y1, 0xDC, pal_heart, 0);
    two_digits(buf, h->hearts);
    hud_text(x + 8, y1, buf, pal_text, 0);
    if (h->mul == 1) hud_text(x + 32, y1, "II", pal_text, 0);
    else if (h->mul >= 2) hud_text(x + 32, y1, "III", pal_text, 0);
}
static void draw_compact_unjoined(int x, int y0, int number, int hue) {
    char buf[4];
    tint = hue;
    snprintf(buf, sizeof buf, "P%d", number);
    hud_text(x, y0, buf, hud_palette(3, 7), 1);
    if ((frame_no / 30) & 1) hud_text(x, y0 + 8, "START", hud_palette(3, 0), 0);
}

/* the player-2 layout (PRG-RAM $60xx), also players 3/4's saved copies */
static void info_from_copy(hud_info *h, const uint8_t *c, int number, int hue) {
    h->number = number; h->hue = hue;
    h->lives = c[0x28]; h->hp = c[0x0C]; h->hearts = c[0x77]; h->mul = c[0x7A]; h->sub = c[0x79];
    h->down = c[0x25] != 0; h->out = c[0x33] != 0; h->wait_frames = (c[0x27] << 8) | c[0x26];
}

#define HUE_P1 main_colour(0)         /* each player's clothes colour */
#define HUE_P2 main_colour(1)
#define HUE_P3 main_colour(2)
#define HUE_P4 main_colour(3)

int nes_show_boss_bar = 1;             /* set by the front end (Settings) */
int nes_start_stage = 0;               /* testing only: see stage_loader() */
int nes_no_timer = 0;                  /* "No time limit": the stage timer neither counts down nor shows */

/* bank 0 $BD6F: the sprite builder is about to draw object X. The whip (objects 1
   and 2) is placed relative to Simon with 8-bit screen x, so near a screen edge its
   wind-up or tip wraps around and showed up on the far side of the screen. */
/* bank 0 $811F / $BE3B / $BE9D: the sprite builders store a piece's screen x (object x
   plus the piece's signed offset, 8 bits). Near a screen edge that wraps around, which
   is how Simon's whip wind-up behind him showed up on the far side of the screen. The
   store is done here, and a piece that wrapped is moved off screen instead. */
extern uint8_t rt_oam_owner_buf[64];
static void store_oam_x(int pos, uint16_t next) {
    ram[0x203 + X] = A;
    /* object 0 is a player; the hack draws the other player after the object loop ($BB40) */
    rt_oam_owner_buf[(X >> 2) & 63] = ram[5] == 0 || ram[5] >= 0x1C;
    if (pos < 0 || pos > 255) ram[0x200 + X] = 0xF4;
    cyc += 5; pc = next;
}
int xp_hook_oam_x(void) {
    int off = (int8_t)rom_byte((uint16_t)((ram[8] | ram[9] << 8) + Y));
    store_oam_x(ram[2] + off, pc == 0x811F ? 0x8122 : 0xBE3E);
    return 1;
}
int xp_hook_oam_x_flip(void) {
    int off = (int8_t)rom_byte((uint16_t)((ram[8] | ram[9] << 8) + Y));
    store_oam_x(ram[2] - 8 - off, 0xBEA0);
    return 1;
}

/* With the Portuguese version of the ROM, the title screen's text in English instead (the
   English ROM needs nothing: "APERTE START" isn't found and this does nothing).
   Nothing is copied in: the text is read from the player's own ROM, a few Portuguese
   words in it are swapped for English ones, and it is written back in the same number
   of bytes, so nothing else in the ROM moves.

   The title screen text is a run-length stream the game decodes into the screen:
   $D4 count value = a run, anything else = one tile. Letters are tiles $E5-$FE (A-Z),
   $00 is a space and $10 the copyright sign. */
#define TT_RUN 0xD4
static int tt_tile(char ch) {
    if (ch >= 'A' && ch <= 'Z') return 0xE5 + (ch - 'A');
    if (ch == ' ') return 0x00;
    if (ch == '@') return 0x10;                    /* the copyright sign */
    return -1;
}
static int tt_encode(const char *s, uint8_t *out) { int n = 0; for (; *s; s++) out[n++] = (uint8_t)tt_tile(*s); return n; }

/* decode stream bytes into tiles; returns the number of tiles, or -1 */
static int tt_decode(const uint8_t *in, int len, uint8_t *t, int cap) {
    int n = 0;
    for (int i = 0; i < len;) {
        if (in[i] == TT_RUN) {
            if (i + 2 >= len || n + in[i + 1] > cap) return -1;
            for (int k = 0; k < in[i + 1]; k++) t[n++] = in[i + 2];
            i += 3;
        } else { if (n >= cap) return -1; t[n++] = in[i++]; }
    }
    return n;
}
/* encode tiles into exactly `len` stream bytes (runs of spaces where room allows); 0 if they don't fit */
static int tt_encode_stream(const uint8_t *t, int n, uint8_t *out, int len) {
    /* first pass: runs for every stretch of 4+ spaces; count the bytes */
    int need = 0, runs = 0;
    for (int i = 0; i < n;) {
        int j = i; while (j < n && t[j] == 0 && j - i < 255) j++;
        if (j - i >= 4) { need += 3; runs++; i = j; } else { need++; i++; }
    }
    if (need > len) return 0;
    /* spare bytes: write some runs (or the end of a run) out as single spaces until the length is exact */
    int spare = len - need, o = 0;
    for (int i = 0; i < n;) {
        int j = i; while (j < n && t[j] == 0 && j - i < 255) j++;
        int r = j - i;
        if (r < 4) { out[o++] = t[i++]; continue; }
        int lit = 0;
        if (spare >= r - 3) { lit = r; spare -= r - 3; }               /* the whole run as spaces */
        else if (spare > 0 && r - spare >= 4) { lit = spare; spare = 0; } /* a shorter run, then spaces */
        if (lit < r) { out[o++] = TT_RUN; out[o++] = (uint8_t)(r - lit); out[o++] = 0; }
        for (int k = 0; k < lit; k++) out[o++] = 0;
        i = j;
    }
    if (o != len) return 0;
    return 1;
}
/* replace `from` with `to` in the tiles: centred where it was, or (keep_end) ending where it ended */
static int tt_replace(uint8_t *t, int n, const char *from, const char *to, int keep_end) {
    uint8_t f[40], r[40];
    int fl = tt_encode(from, f), rl = tt_encode(to, r);
    for (int i = 0; i + fl <= n; i++) {
        if (memcmp(t + i, f, (size_t)fl)) continue;
        int d = rl - fl, start = keep_end ? i - d : i - (d > 0 ? (d + 1) / 2 : -(-d / 2));
        int lo = i < start ? i : start, hi = (i + fl > start + rl ? i + fl : start + rl);
        if (lo < 0 || hi > n) return 0;
        for (int k = lo; k < hi; k++)                   /* only spaces may be taken over */
            if ((k < i || k >= i + fl) && t[k] != 0) return 0;
        for (int k = i; k < i + fl; k++) t[k] = 0;
        memcpy(t + start, r, (size_t)rl);
        return 1;
    }
    return 0;
}

void xp_patch_rom(uint8_t *prg, size_t len) {
    /* the title screen text: from the "APERTE START" line to the end of the credits */
    uint8_t key[16];
    int kl = tt_encode("APERTE START", key);
    uint8_t *p0 = NULL;
    for (size_t i = 0; i + (size_t)kl <= len; i++) if (!memcmp(prg + i, key, (size_t)kl)) { p0 = prg + i; break; }
    if (!p0) return;                                    /* already English, or a different ROM */
    int avail = (int)(prg + len - p0);
    int span = 0;                                       /* up to the credits' last word */
    uint8_t last[16]; int ll = tt_encode("SOURCE", last);
    for (int i = 0; i + ll <= avail && i < 512; i++) if (!memcmp(p0 + i, last, (size_t)ll)) { span = i + ll; break; }
    if (!span) return;
    while (span + 3 <= avail && p0[span] == TT_RUN) span += 3;   /* and the spaces after it */
    if (span < avail && p0[span] == 0) span++;
    /* include the spaces before "APERTE" too */
    while (p0 > prg && p0[-1] == 0) { p0--; span++; }
    uint8_t t[2048], out[512];
    int n = tt_decode(p0, span, t, sizeof t);
    if (n < 0 || span > (int)sizeof out) return;
    int ok = tt_replace(t, n, "APERTE START", "PUSH START", 0) &&
             tt_replace(t, n, "TM E", "TM AND", 1) &&
             tt_replace(t, n, "LICENCIADO", "LICENSED", 0);
    if (ok && tt_encode_stream(t, n, out, span)) memcpy(p0, out, (size_t)span);
}

/* bank 0 $BD53: the sprite builder starts a new frame's sprites */
int xp_hook_sprites_begin(void) { memset(rt_oam_owner_buf, 0, sizeof rt_oam_owner_buf); return 0; }

/* bank 6 $A0AF: JSR $A2AF, the timer's tick (every 64 frames in normal play).
   With no time limit, skip it; the low-time warning check after it runs as usual. */
int xp_hook_timer_tick(void) {
    if (!nes_no_timer) return 0;
    cyc += 6; pc = 0xA0B2; return 1;
}

/* While a room or stage is loading, the game blanks its status bar and player 2's values
   are briefly zero. The HUD then keeps showing what it showed last. */
static int hud_loading(void) {
    return (ram[0x18] == 0x05 && ram[0x19] != 0x06) || ram[0x18] == 0x06;
}
static hud_info cached_top[2];
static int have_cache;

/* boss health: $01A9 (0-64), shown while a boss fight has the camera locked ($48) */
static void draw_boss_bar(int y) {
    int pal_text = hud_palette(3, 0), pal_bar = hud_palette(3, 7);
    int hp = ram[0x1A9];
    if (hp > 0x40) hp = 0x40;
    int x = 44;
    tint = 0x16;                                           /* red, like the original game's enemy bar */
    hud_text(x, y, "BOSS", pal_text, 0);
    int halves = (hp + 1) / 2;                             /* 64 health = 32 half cells = 16 tiles */
    for (int t = 0; t < 16; t++) {
        int k = halves - t * 2;
        hud_tile(x + 40 + t * 8, y, k >= 2 ? 0xDA : k == 1 ? 0xF0 : 0xDB, pal_bar, 1);
    }
}

/* The top status bar, redrawn in the same style: players 1 and 2 side by side, and the
   boss's health under them (or the time, when it runs low). */
static void draw_top_hud(void) {
    int split = rt_split_line();
    if (split < 30 || split > 60) return;                  /* the game's status bar isn't up (it splits at 38) */
    int loading = hud_loading() && have_cache;
    hud_fill(0, 0, 256, 48);                               /* nothing shows through the status bar */
    if (!loading) {
        hud_info *h = &cached_top[0];
        h->number = 1; h->hue = HUE_P1;
        h->lives = ram[0x2A] ? ram[0x2A] - 1 : 0;          /* the game shows its count minus the life in play */
        h->hp = ram[0x45]; h->hearts = ram[0x71]; h->mul = ram[0x64]; h->sub = ram[0x15B];
        h->down = rt_sram_read(0x60BB) != 0; h->out = h->down && p1_out();
        h->wait_frames = rt_sram_read(0x60BC) | rt_sram_read(0x60BD) << 8;
        uint8_t c2[0x80];
        for (int k = 0; k < 0x80; k++) c2[k] = rt_sram_read((uint16_t)(0x6000 + k));
        info_from_copy(&cached_top[1], c2, 2, HUE_P2);
        if (!cached_top[1].hp && !cached_top[1].down) {
            /* player 2 hasn't been set up yet (stage intro): the hack starts them like player 1 */
            cached_top[1].hp = h->hp; cached_top[1].lives = h->lives; cached_top[1].hearts = h->hearts;
            cached_top[1].mul = 0; cached_top[1].sub = 0;
        }
        have_cache = 1;
    }
    if (nx() >= 6) {                                       /* eight players: P1-P4 up here, compact */
        draw_compact(2, 15, &cached_top[0]);
        if (p2_joined || !two_player_mode()) draw_compact(66, 15, &cached_top[1]);
        else draw_compact_unjoined(66, 15, 2, HUE_P2);
        for (int i = 0; i < 2; i++) {
            const xplayer *p = &xp[i];
            if (!p->joined) { if (coop_active()) draw_compact_unjoined(130 + i * 64, 15, 3 + i, main_colour(2 + i)); continue; }
            hud_info h;
            info_from_copy(&h, p->ctx, 3 + i, main_colour(2 + i));
            draw_compact(130 + i * 64, 15, &h);
        }
    } else {
        draw_band(4, 15, &cached_top[0]);
        if (p2_joined || !two_player_mode()) draw_band(132, 15, &cached_top[1]);
        else {                                             /* player 2 hasn't joined yet */
            tint = HUE_P2;
            hud_text(132, 15, "P2", hud_palette(3, 7), 1);
            if ((frame_no / 30) & 1) hud_text(132, 23, "PUSH START", hud_palette(3, 0), 0);
        }
    }
    if (nes_show_boss_bar && ram[0x48] && ram[0x18] == 0x05) draw_boss_bar(35);
    else if (!nes_no_timer && ram[0x18] == 0x05 && ram[0x19] == 0x06 && !ram[0x43] && ram[0x42] < 0x60 && ((frame_no >> 4) & 1 || ram[0x42] >= 0x30)) {
        /* the time and stage line is gone; the timer only shows when it is running low */
        char buf[12] = "TIME 00";
        buf[5] = (char)('0' + (ram[0x42] >> 4)); buf[6] = (char)('0' + (ram[0x42] & 15));
        tint = 0x16;
        hud_text(100, 35, buf, hud_palette(3, 0), 0);
    }
}

static void draw_hud(void) {
    draw_top_hud();
    if (ram[0x19] != 0x06 && rt_split_line() < 30) return;
    hud_fill(0, 224, 256, 16);                             /* nothing shows through the bottom bar either */
    if (nx() > 2) {                                        /* six or eight players: four compact blocks */
        int first = nx() >= 6 ? 2 : 0;                     /* eight players: players 5-8 down here */
        for (int s = 0; s < 4; s++) {
            int i = first + s;
            const xplayer *p = &xp[i];
            if (!p->joined) { if (coop_active()) draw_compact_unjoined(2 + s * 64, 224, 3 + i, main_colour(2 + i)); continue; }
            hud_info h;
            info_from_copy(&h, p->ctx, 3 + i, main_colour(2 + i));
            draw_compact(2 + s * 64, 224, &h);
        }
        return;
    }
    for (int i = 0; i < 2; i++) {
        const xplayer *p = &xp[i];
        int x = i * 128 + 4;
        if (!p->joined) {
            if (hint_frames <= 0 || !coop_active()) continue;
            tint = i == 0 ? HUE_P3 : HUE_P4;
            hud_text(x, 224, i == 0 ? "P3" : "P4", hud_palette(3, 7), 1);
            if ((frame_no / 30) & 1) hud_text(x, 232, "PUSH START", hud_palette(3, 0), 0);
            continue;
        }
        hud_info h;
        info_from_copy(&h, p->ctx, 3 + i, i == 0 ? HUE_P3 : HUE_P4);
        draw_band(x, 224, &h);
    }
}

/* ------------------------------------------------------------------ outlines
   Where a player's clothes colour is close to the background right next to them, that
   background pixel becomes an outline (black, or white around a dark colour), so a Simon
   in any colour stays visible. Simon's own dark edges against a dark background are how
   the game draws him and are left alone, as is anything that already contrasts. */
static int luma(uint32_t c) { return (int)((((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8); }
static int close_colours(uint32_t a, uint32_t b) {
    int dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255), dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255), db = (int)(a & 255) - (int)(b & 255);
    return dr * dr * 3 + dg * dg * 4 + db * db * 2 < 40 * 40 * 9;
}
static void outline_players(int top, int bottom) {
    if (top < 1) top = 1;
    if (bottom > 239) bottom = 239;
    uint32_t black = rt_rgb(0x0F), white = rt_rgb(0x30), mainc[9];
    for (int p = 1; p <= 8; p++) mainc[p] = rt_rgb(main_colour(p - 1));
    for (int y = top; y < bottom; y++) {
        if (!rt_player_rows[y] && !rt_player_rows[y - 1] && !(y + 1 < 240 && rt_player_rows[y + 1])) continue;   /* no player near this line */
        for (int x = 1; x < 255; x++) {
            int i = y * 256 + x;
            if (rt_player_mask[i]) continue;
            int who = rt_player_mask[i - 1] ? rt_player_mask[i - 1] : rt_player_mask[i + 1] ? rt_player_mask[i + 1]
                    : (y > top && rt_player_mask[i - 256]) ? rt_player_mask[i - 256] : (y + 1 < bottom ? rt_player_mask[i + 256] : 0);
            if (!who || who > 8) continue;
            if (!close_colours(mainc[who], nes_framebuffer[i])) continue;
            nes_framebuffer[i] = luma(mainc[who]) > 72 ? black : white;
        }
    }
}

/* ------------------------------------------------------------------ player 2 joins with Start
   In TWO PLAYERS mode player 2 now joins like players 3 and 4: until they press Start
   they are held as a downed player with no lives whose respawn never comes (off screen,
   not holding the camera, not a target, and not keeping the game going). Start lets the hack's own respawn put them on player 1.
   Out of lives, they stay down until the next checkpoint (checkpoint_revive). */
uint8_t rt_pad(int i);
static void p2_join_rules(void) {
    if (ram[0x18] < 0x04) { p2_joined = 0; return; }       /* title screen: a new game starts with player 2 out */
    uint8_t btn = rt_pad(1);
    int start = (btn & BTN_START) && !p2_start_prev;
    p2_start_prev = btn & BTN_START;
    int playing = ram[0x18] == 0x05 && ram[0x19] == 0x06;
    if (!p2_joined) {
        rt_sram_write(0x6025, 1);                          /* down ... */
        rt_sram_write(0x6026, 0x58); rt_sram_write(0x6027, 0x02);   /* ... with a respawn that never comes */
        rt_sram_write(0x6046, 0xF4);                       /* parked off screen */
        /* ... and out of lives. If they had lives in reserve, the hack would refuse to end
           the game when player 1 runs out: it hands the game to player 2 instead, which
           brought back the old HUD, spawned player 2 uninvited and then froze. */
        rt_sram_write(0x6033, 1);
        rt_sram_write(0x6028, 0);
        if (start && playing && !rt_sram_read(0x60BB)) {   /* join on player 1 (who must be up) */
            p2_joined = 1;
            rt_sram_write(0x6033, 0); rt_sram_write(0x6028, 3);   /* in with three lives */
            rt_sram_write(0x6026, 0); rt_sram_write(0x6027, 0);
        }
    }
}

/* ------------------------------------------------------------------ checkpoints
   Players who ran out of lives come back at the next checkpoint (a new stage section, or
   everyone going back to one) with their lives restored: three spare lives each. */
static void checkpoint_revive(void) {
    if (p1_out()) {
        set_p1_out(0);
        ram[0x2A] = 4;                                     /* the game counts the life in play: shows 03 */
        if (rt_sram_read(0x60BB)) { rt_sram_write(0x60BC, 1); rt_sram_write(0x60BD, 0); }   /* respawn now */
    }
    if (two_player_mode() && p2_joined && rt_sram_read(0x6033)) {
        rt_sram_write(0x6033, 0); rt_sram_write(0x6028, 3);
        rt_sram_write(0x6026, 0); rt_sram_write(0x6027, 0);   /* the hack's respawn puts them on player 1 */
    }
    for (int i = 0; i < nx(); i++)
        if (xp[i].joined && xp[i].ctx[0x33]) {
            xp[i].ctx[0x33] = 0; xp[i].ctx[0x28] = 3;
            xp[i].ctx[0x26] = 0; xp[i].ctx[0x27] = 0;
        }
}

/* A teammate reached the door to the next section while player 1 was out. The door leads
   to a new checkpoint, so player 1 comes back now, with his lives, standing where that
   teammate is; next frame his own door check opens the door, and everyone comes through
   with him as usual. (A door opened by a teammate while he was out walked nobody through
   it: the teammate was left behind and died, and player 1 reappeared in the wrong place.) */
static void door_revive(int by) {
    const uint8_t *src = NULL;
    uint8_t c2[0x80];
    if (by >= 0 && by < nx() && xp[by].joined) src = xp[by].ctx;
    else { for (int k = 0; k < 0x80; k++) c2[k] = rt_sram_read((uint16_t)(0x6000 + k)); src = c2; }
    for (unsigned k = 0; k < sizeof stance_live / sizeof stance_live[0]; k++) ram[stance_live[k]] = src[stance_copy[k] - 0x6000];
    ram[0x45] = 0x40;                                      /* full health */
    ram[0x5B] = 0x60;                                      /* as the hack's own respawn does */
    ram[0x300] = 0;                                        /* ... which also shows him again (the hack hides a downed player 1 with $0300) */
    rt_sram_write(0x60BB, 0); rt_sram_write(0x60BC, 0); rt_sram_write(0x60BD, 0);
    set_p1_out(0);
    ram[0x2A] = 4;
}

/* ------------------------------------------------------------------ the stage loader (testing only)
   Used by the headless test harness (CV_START) to start new games at any of the 18 stages;
   it was a player setting but was taken out of the apps (they always leave it at 0). When a new game's intro ends and the first stage is about to load (mode
   $04 -> $05/$00), the stage number is changed and the game is sent through its own
   checkpoint restart (mode $06), which knows every stage's start area and position. That
   restart takes a life, so it's given back once the stage is up. */
static void stage_loader(void) {
    static uint8_t prev_mode;
    static int give_life_back;
    if (nes_start_stage > 0 && nes_start_stage < 18 && prev_mode == 0x04 && ram[0x18] == 0x05 && ram[0x19] == 0x00) {
        ram[0x28] = (uint8_t)nes_start_stage;
        ram[0x18] = 0x06; ram[0x19] = 0x06;               /* the game's checkpoint restart */
        give_life_back = 1;
    }
    if (give_life_back && ram[0x18] == 0x05 && ram[0x19] == 0x06) { ram[0x2A] = 4; give_life_back = 0; }
    prev_mode = ram[0x18];
}

/* ------------------------------------------------------------------ per frame (at vblank) */
static int restart_seen;
void xp_frame(void) {
    frame_no++;
    stage_loader();
    if (ram[0x18] < 0x04 || ram[0x18] == 0x0D) set_p1_out(0);   /* title screen, game over: start fresh */
    if (door_pending != -2) {
        if (p1_out() && rt_sram_read(0x60BB) && ram[0x18] == 0x05) door_revive(door_pending);
        door_pending = -2;
    }
    apply_player_colours(two_player_mode());
    if (two_player_mode()) p2_join_rules();
    if (ram[0x18] == 0x06) restart_seen = 1;              /* checkpoint restart in progress */
    if (!coop_active()) {
        /* two-player mode between rooms and stages (intro walk, doors, loading, restarts):
           keep the new HUD up so the game's own status bar never shows through */
        if (two_player_mode() && ram[0x18] >= 0x04) draw_hud();
        return;
    }
    if (restart_seen && ram[0x19] == 0x06) {
        /* everyone went back to the checkpoint: downed players 3/4 come back with them
           (zeroing the respawn timer lets the hack's own respawn put them on player 1) */
        restart_seen = 0;
        checkpoint_revive();
        for (int i = 0; i < nx(); i++)
            if (xp[i].joined && xp[i].ctx[0x25] && !xp[i].ctx[0x33]) { xp[i].ctx[0x26] = 0; xp[i].ctx[0x27] = 0; }
    }
    if (p1_out() && rt_sram_read(0x60BB)) { rt_sram_write(0x60BC, 0x58); rt_sram_write(0x60BD, 0x02); }   /* stays down */
    clip_top = rt_split_line() >= 0 ? rt_split_line() + 2 : 0;
    if (ram[0x28] != last_stage) { hint_frames = 300; checkpoint_revive(); }   /* a new stage section */
    last_stage = ram[0x28];
    if (hint_frames > 0) hint_frames--;

    for (int i = nx(); i < MAXX; i++) xp[i].joined = 0;  /* fewer players chosen: the rest leave */
    for (int i = 0; i < nx(); i++) {
        xplayer *p = &xp[i];
        uint8_t btn = rt_xpad(i);
        int start = (btn & BTN_START) && !p->start_prev;
        p->start_prev = btn & BTN_START;
        if (start) {
            if (!p->joined) { spawn(p); p->joined = 1; p->prev = game_order(btn); }
        }
    }
    if (ram[0x19] == 0x06)
        for (int i = 0; i < nx(); i++) if (xp[i].joined && !xp[i].ctx[0x25]) draw_player(&xp[i], i);
    if (nes_outline_players && ram[0x19] == 0x06) outline_players(clip_top, any_joined() ? 224 : 240);
    draw_hud();
}

size_t xp_state_size(void) { return sizeof xp + sizeof p2_joined; }
void xp_state_save(uint8_t *p) { memcpy(p, xp, sizeof xp); memcpy(p + sizeof xp, &p2_joined, sizeof p2_joined); }
void xp_state_load(const uint8_t *p) { memcpy(xp, p, sizeof xp); memcpy(&p2_joined, p + sizeof xp, sizeof p2_joined); }

#include <stdio.h>
void xp_debug_set(int i, int a, int v) { xp[i].ctx[a - 0x6000] = (uint8_t)v; }
void xp_debug_unjoin(void) { for (int i = 0; i < MAXX; i++) xp[i].joined = 0; }
void xp_debug_door(void) { door_pending = -1; }   /* testing: as if player 2 reached a door */
void xp_debug_kill(void) { for (int i = 0; i < MAXX; i++) if (xp[i].joined) xp[i].ctx[0x0C] = 0; }
void xp_debug(int fr) {
    printf("F%d P1hp=%d P2hp=%d P1 x=%d P2 x=%d y=%d frame=%02X scroll=%02X%02X p2scr=%02X%02X p2st=%02X p2in=%02X\n", fr, ram[0x45], rt_sram_read(0x600C), ram[0x38C], rt_sram_read(0x6049), rt_sram_read(0x6046), rt_sram_read(0x6040), ram[0x2F], ram[0x2E], rt_sram_read(0x6016), rt_sram_read(0x6015), rt_sram_read(0x6052), rt_pad(1));
    for (int i = 0; i < MAXX; i++) {
        const uint8_t *c = xp[i].ctx;
        if (xp[i].joined) printf("W%d P%d world=%d screen=%d scroll=%d\n", fr, i + 3, c[0x0A] | c[0x0B] << 8, c[0x49], ram[0x2E] | ram[0x2F] << 8);
        if (xp[i].joined) printf("F%d P%d dead=%d out=%d hp=%d lives=%d hearts=%d x=%d y=%d frame=%02X state=%02X sub=%02X whip=%d stage=%02X/%02X\n",
            fr, i + 3, c[0x25], c[0x33], c[0x0C], c[0x28], c[0x77], c[0x49], c[0x46], c[0x40], c[0x52], c[0x79], c[0x76], c[0x2B], c[0x2C]);
    }
}
