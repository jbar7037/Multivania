/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
// Settings shared by the macOS front end and its Preferences window.
#import <Cocoa/Cocoa.h>
#import <GameController/GameController.h>
#include "nes.h"

enum { ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_A, ACT_B, ACT_START, ACT_SELECT, ACT_COUNT };
#define NPLAYERS 8           /* players 5-8 only take part in the experimental six/eight-player modes */
#define NSLOTS 2              /* two bindings per action, per device */
#define KEY_NONE (-1)

/* controller elements that can be bound */
enum {
    PE_NONE = 0, PE_A, PE_B, PE_X, PE_Y, PE_LB, PE_RB, PE_LT, PE_RT, PE_MENU, PE_OPTIONS, PE_L3, PE_R3,
    PE_DUP, PE_DDOWN, PE_DLEFT, PE_DRIGHT, PE_LSUP, PE_LSDOWN, PE_LSLEFT, PE_LSRIGHT,
    PE_RSUP, PE_RSDOWN, PE_RSLEFT, PE_RSRIGHT, PE_COUNT
};

/* controller assignment per player */
#define PAD_NONE (-2)
#define PAD_AUTO (-1)          /* player N uses the Nth connected controller */

typedef struct {
    int version;
    int key[NPLAYERS][ACT_COUNT][NSLOTS];     /* macOS virtual key codes, KEY_NONE = unbound */
    int pad[NPLAYERS][ACT_COUNT][NSLOTS];     /* PE_* */
    int controller_for[NPLAYERS];             /* PAD_NONE, PAD_AUTO or a controller index 0-3 */
    int scale;                                /* window scale 2-5 */
    int square_pixels;                        /* 0 = 8:7 like a TV, 1 = square */
    int scanlines;                            /* 0-100 % darkening of every other line */
    int volume;                               /* 0-100 */
    int original_flicker, original_slowdown;
    int unused_wide[2];                       /* were the widescreen options (kept so saved settings still load) */
    int show_fps;                             /* FPS counter in the corner */
    int show_boss_bar;                        /* boss health bar under the player 1/2 bars */
    int no_timer;                             /* no time limit: timer frozen and hidden */
    int player_colour[NPLAYERS];              /* index into nes_colour_names */
    int picture_palette;                      /* 0 standard, 1 TV composite, 2 sepia, 3 grayscale */
    int saturation, brightness, contrast, gamma;   /* 100 / 0 / 100 / 100 = unchanged */
    int smooth;                               /* smooth (bilinear) scaling instead of sharp pixels */
    int outline_players;                      /* outline players where they blend into the background */
    int max_players;                          /* 4 (standard), 6 or 8 (experimental) */
    int unused_start_stage;                   /* was the stage loader (removed; kept so saved settings still load) */
} Settings;

extern Settings gSettings;
extern const uint8_t kActionBit[ACT_COUNT];
extern NSString *const kActionNames[ACT_COUNT];

void settings_defaults(Settings *s);

/* picture presets (View ▸ Picture, Settings ▸ Picture) */
typedef struct { const char *name; int palette, saturation, brightness, contrast, gamma, scanlines, smooth; } PicturePreset;
extern const PicturePreset kPicturePresets[];
extern const int kPicturePresetCount;
int picture_preset_current(void);            /* the preset the settings match, or -1 (custom) */
void picture_preset_apply(int i);
void settings_defaults_for_player(Settings *s, int player);
void settings_load(void);
void settings_save(void);

NSString *key_name(int code);
NSString *pad_element_name(int e);
BOOL pad_element_pressed(GCExtendedGamepad *g, int e);
uint8_t pad_buttons_for_player(int player);

/* every connected controller, GameController ones first, then generic HID pads (gamepads_mac.m) */
extern NSString *const GamepadsChangedNotification;
void gamepads_start(void);
int gamepad_count(void);
NSString *gamepad_name(int index);
BOOL gamepad_is_generic(int index);
BOOL gamepad_pressed(int index, int element);
NSString *gamepad_element_label(int element, BOOL generic);
int gamepad_index_for_player(int player);      /* -1 = none */

/* implemented by the app delegate */
void app_settings_changed(void);
/* save states (main_mac.m) */
#define NSTATE_SLOTS 9
NSString *app_state_path(int slot, NSString *ext);
void app_state_save(int slot);
BOOL app_state_load(int slot);
void app_state_delete(int slot);
int app_state_current_slot(void);
void app_state_show_folder(void);
