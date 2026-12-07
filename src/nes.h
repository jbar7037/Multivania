/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
/* Public interface of the port's runtime, used by the frontends. */
#ifndef CV_NES_H
#define CV_NES_H
#include <stdint.h>
#include <stddef.h>

enum { BTN_A = 1, BTN_B = 2, BTN_SELECT = 4, BTN_START = 8, BTN_UP = 16, BTN_DOWN = 32, BTN_LEFT = 64, BTN_RIGHT = 128 };

typedef struct {
    int sprite_limit;     /* 0 = draw every sprite on every line (no flicker); 1 = original 8-per-line limit */
    int extra_cycles;     /* extra CPU cycles given to the game each frame (removes slowdown); 0 = original */
    int sample_rate;      /* audio output rate */
} nes_config;

/* Returns 0 on success, or an error message. */
const char *nes_load(const uint8_t *rom, size_t len, const nes_config *cfg);
void nes_reset(void);
uint8_t nes_peek(uint16_t addr);        /* read the game's RAM (for the FPS counter) */
void nes_run_frame(void);
void nes_set_buttons(int pad, uint8_t buttons);
void nes_set_config(const nes_config *cfg);

extern uint32_t nes_framebuffer[256 * 240];   /* 0xAARRGGBB */
void nes_set_picture(int palette, int saturation, int brightness, int contrast, int gamma);
                                              /* palette 0 standard, 1 NTSC composite, 2 sepia, 3 grayscale */
extern int nes_player_colour[8];               /* index into the player colour list (extra_players.c) */
extern const char *const nes_colour_names[];
extern const int nes_colour_count;
uint32_t nes_colour_rgb(int colour);           /* 0xRRGGBB of a player colour, in the current picture settings */
extern int nes_max_players;                    /* 4, or 6 / 8 (experimental) */
extern int nes_outline_players;                /* outline players where they blend into the background */
extern int nes_start_stage;                   /* testing only (headless CV_START): new games start at this stage; the apps leave it 0 */
extern int nes_no_timer;                      /* no time limit: the stage timer is frozen and hidden */
extern int nes_show_boss_bar;                 /* boss health bar in the two-player HUD (default on) */

/* Audio: mono int16 samples in a lock-free ring. */
int nes_audio_available(void);
int nes_audio_read(int16_t *out, int n);
void nes_audio_rate_adjust(double ratio);     /* nudges the resampler to keep the ring at a steady fill */

/* Save states (whole-machine snapshot). */
size_t nes_state_size(void);
void nes_state_save(uint8_t *buf);
void nes_state_load(const uint8_t *buf);

/* Debug: counts of instructions run by the fallback interpreter vs recompiled blocks. */
extern uint64_t nes_interp_count;
void nes_profile_dump(const char *path);
#endif
