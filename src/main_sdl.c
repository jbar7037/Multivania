/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
/* Multivania: the SDL2 front end (Windows and Linux).
 *
 * Window, audio, keyboard and up to eight game controllers, save states with pictures,
 * and an in-game Settings menu (Esc) with the same options as the Mac app. Settings are
 * kept in settings.ini and save states in States/, both in the per-user folder
 * (%APPDATA%\Multivania on Windows, ~/.local/share/Multivania on Linux).
 */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "nes.h"
#include "font_sdl.h"

#define SAMPLE_RATE 48000
#define AUDIO_TARGET 1600
#define NP 8
#define NSLOT 2
#define NSTATE 9
enum { A_UP, A_DOWN, A_LEFT, A_RIGHT, A_JUMP, A_WHIP, A_START, A_SELECT, NACT };
static const uint8_t kBit[NACT] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B, BTN_START, BTN_SELECT};
static const char *const kActName[NACT] = {"Up", "Down", "Left", "Right", "Jump (A)", "Whip (B)", "Start", "Select"};
static const char *const kActKey[NACT] = {"up", "down", "left", "right", "jump", "whip", "start", "select"};

/* ------------------------------------------------------------------ settings */
#define CTRL_NONE (-2)
#define CTRL_AUTO (-1)
/* controller elements: 0 none, 1-15 buttons (SDL button + 1), 32+ axis directions */
#define PAD_AX(axis, pos) (32 + (axis) * 2 + (pos))
typedef struct {
    int key[NP][NACT][NSLOT];          /* SDL scancodes, 0 = unbound */
    int pad[NP][NACT][NSLOT];
    int controller_for[NP];
    int scale, fullscreen, square_pixels, smooth, scanlines;
    int picture_palette, saturation, brightness, contrast, gamma;
    int volume, original_flicker, original_slowdown, no_timer, show_boss_bar, show_fps;
    int player_colour[NP], outline_players, max_players, slot;
} Settings;
static Settings S;

typedef struct { const char *name; int palette, saturation, brightness, contrast, gamma, scanlines, smooth; } Preset;
static const Preset kPresets[] = {
    {"Original", 0, 100, 0, 100, 100, 0, 0},       {"Vivid", 0, 140, 0, 108, 100, 0, 0},
    {"Extra Vivid", 0, 180, 3, 115, 105, 0, 0},    {"Bright Arcade", 0, 125, 8, 105, 120, 0, 0},
    {"Retro TV", 1, 110, 0, 100, 100, 45, 1},      {"Dark Castle", 0, 115, -8, 125, 90, 20, 0},
    {"Soft Pastel", 0, 70, 8, 90, 110, 0, 1},      {"Old Film", 2, 100, 0, 110, 100, 30, 0},
    {"Black & White", 3, 100, 0, 115, 100, 0, 0},
};
#define NPRESET ((int)(sizeof kPresets / sizeof kPresets[0]))
static const char *const kPaletteNames[] = {"Standard", "TV composite", "Sepia", "Grayscale"};

static int preset_current(void) {
    for (int i = 0; i < NPRESET; i++) {
        const Preset *p = &kPresets[i];
        if (p->palette == S.picture_palette && p->saturation == S.saturation && p->brightness == S.brightness &&
            p->contrast == S.contrast && p->gamma == S.gamma && p->scanlines == S.scanlines && p->smooth == S.smooth) return i;
    }
    return -1;
}
static void preset_apply(int i) {
    const Preset *p = &kPresets[i];
    S.picture_palette = p->palette; S.saturation = p->saturation; S.brightness = p->brightness;
    S.contrast = p->contrast; S.gamma = p->gamma; S.scanlines = p->scanlines; S.smooth = p->smooth;
}

static void defaults_for_player(int p) {
    static const int keys[3][NACT] = {
        {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_RETURN, SDL_SCANCODE_TAB},
        {SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_G, SDL_SCANCODE_F, SDL_SCANCODE_1, SDL_SCANCODE_2},
        {SDL_SCANCODE_I, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L, SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_7, SDL_SCANCODE_8},
    };
    static const int pad[NACT][NSLOT] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP + 1, PAD_AX(SDL_CONTROLLER_AXIS_LEFTY, 0)},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN + 1, PAD_AX(SDL_CONTROLLER_AXIS_LEFTY, 1)},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT + 1, PAD_AX(SDL_CONTROLLER_AXIS_LEFTX, 0)},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1, PAD_AX(SDL_CONTROLLER_AXIS_LEFTX, 1)},
        {SDL_CONTROLLER_BUTTON_B + 1, SDL_CONTROLLER_BUTTON_Y + 1},   /* jump: right face button (and top) */
        {SDL_CONTROLLER_BUTTON_A + 1, SDL_CONTROLLER_BUTTON_X + 1},   /* whip: bottom face button (and left) */
        {SDL_CONTROLLER_BUTTON_START + 1, 0},
        {SDL_CONTROLLER_BUTTON_BACK + 1, 0},
    };
    for (int a = 0; a < NACT; a++) {
        S.key[p][a][0] = p < 3 ? keys[p][a] : 0;
        S.key[p][a][1] = 0;
        S.pad[p][a][0] = pad[a][0];
        S.pad[p][a][1] = pad[a][1];
    }
    S.controller_for[p] = CTRL_AUTO;
}

static void settings_defaults(void) {
    memset(&S, 0, sizeof S);
    for (int p = 0; p < NP; p++) defaults_for_player(p);
    S.scale = 3; S.volume = 100; S.show_boss_bar = 1; S.outline_players = 1; S.max_players = 4; S.slot = 1;
    S.saturation = 100; S.contrast = 100; S.gamma = 100;
    static const int colour[NP] = {0, 6, 10, 13, 4, 1, 9, 14};
    for (int p = 0; p < NP; p++) S.player_colour[p] = colour[p];
}

static char gPrefDir[1024], gStateDir[1100], gIniPath[1100];

/* controller element names in settings.ini */
static const char *pad_token(int e, char *buf) {
    if (e >= 1 && e <= SDL_CONTROLLER_BUTTON_MAX) {
        const char *n = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)(e - 1));
        return n ? n : "none";
    }
    if (e >= 32) {
        const char *n = SDL_GameControllerGetStringForAxis((SDL_GameControllerAxis)((e - 32) / 2));
        sprintf(buf, "%c%s", (e & 1) ? '+' : '-', n ? n : "?");
        return buf;
    }
    return "none";
}
static int pad_from_token(const char *t) {
    if ((t[0] == '+' || t[0] == '-') && t[1]) {
        SDL_GameControllerAxis ax = SDL_GameControllerGetAxisFromString(t + 1);
        return ax == SDL_CONTROLLER_AXIS_INVALID ? 0 : PAD_AX(ax, t[0] == '+');
    }
    SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(t);
    return b == SDL_CONTROLLER_BUTTON_INVALID ? 0 : b + 1;
}

static void settings_save(void) {
    FILE *f = fopen(gIniPath, "w");
    if (!f) return;
    fprintf(f, "; Multivania settings. Change them in the game with Esc, or edit this file while the game is closed.\n");
    fprintf(f, "[general]\nscale=%d\nfullscreen=%d\nsquare_pixels=%d\nsmooth=%d\nscanlines=%d\npalette=%d\nsaturation=%d\nbrightness=%d\n"
               "contrast=%d\ngamma=%d\nvolume=%d\noriginal_flicker=%d\noriginal_slowdown=%d\nno_timer=%d\nshow_boss_bar=%d\nshow_fps=%d\n"
               "outline_players=%d\nmax_players=%d\nslot=%d\n",
            S.scale, S.fullscreen, S.square_pixels, S.smooth, S.scanlines, S.picture_palette, S.saturation, S.brightness,
            S.contrast, S.gamma, S.volume, S.original_flicker, S.original_slowdown, S.no_timer, S.show_boss_bar, S.show_fps,
            S.outline_players, S.max_players, S.slot);
    for (int p = 0; p < NP; p++) {
        fprintf(f, "\n[player%d]\ncolour=%d\ncontroller=", p + 1, S.player_colour[p]);
        if (S.controller_for[p] == CTRL_AUTO) fprintf(f, "auto\n");
        else if (S.controller_for[p] == CTRL_NONE) fprintf(f, "none\n");
        else fprintf(f, "%d\n", S.controller_for[p] + 1);
        for (int a = 0; a < NACT; a++) {
            fprintf(f, "key_%s=", kActKey[a]);
            for (int k = 0; k < NSLOT; k++) {
                const char *n = S.key[p][a][k] ? SDL_GetScancodeName((SDL_Scancode)S.key[p][a][k]) : "";
                fprintf(f, "%s%s", k ? "," : "", n && *n ? n : "none");
            }
            fprintf(f, "\npad_%s=", kActKey[a]);
            for (int k = 0; k < NSLOT; k++) { char b[40]; fprintf(f, "%s%s", k ? "," : "", pad_token(S.pad[p][a][k], b)); }
            fprintf(f, "\n");
        }
    }
    fclose(f);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void settings_load(void) {
    settings_defaults();
    FILE *f = fopen(gIniPath, "r");
    if (!f) return;
    char line[512];
    int player = -1;
    while (fgets(line, sizeof line, f)) {
        char *e = line + strlen(line);
        while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
        if (line[0] == ';' || !line[0]) continue;
        if (line[0] == '[') { player = -1; sscanf(line, "[player%d]", &player); player--; continue; }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        int n = atoi(v);
        if (player < 0) {
#define F(name, field) if (!strcmp(k, name)) S.field = n;
            F("scale", scale) F("fullscreen", fullscreen) F("square_pixels", square_pixels) F("smooth", smooth)
            F("scanlines", scanlines) F("palette", picture_palette) F("saturation", saturation) F("brightness", brightness)
            F("contrast", contrast) F("gamma", gamma) F("volume", volume) F("original_flicker", original_flicker)
            F("original_slowdown", original_slowdown) F("no_timer", no_timer) F("show_boss_bar", show_boss_bar)
            F("show_fps", show_fps) F("outline_players", outline_players) F("max_players", max_players) F("slot", slot)
#undef F
        } else if (player < NP) {
            if (!strcmp(k, "colour")) S.player_colour[player] = n;
            else if (!strcmp(k, "controller"))
                S.controller_for[player] = !strcmp(v, "auto") ? CTRL_AUTO : !strcmp(v, "none") ? CTRL_NONE : clampi(n - 1, 0, 7);
            else for (int a = 0; a < NACT; a++) {
                int iskey = !strncmp(k, "key_", 4), ispad = !strncmp(k, "pad_", 4);
                if ((!iskey && !ispad) || strcmp(k + 4, kActKey[a])) continue;
                char tmp[256]; snprintf(tmp, sizeof tmp, "%s", v);
                char *c = strchr(tmp, ',');
                const char *parts[2] = {tmp, c ? c + 1 : "none"};
                if (c) *c = 0;
                for (int s = 0; s < NSLOT; s++) {
                    if (iskey) S.key[player][a][s] = strcmp(parts[s], "none") ? SDL_GetScancodeFromName(parts[s]) : 0;
                    else S.pad[player][a][s] = pad_from_token(parts[s]);
                }
            }
        }
    }
    fclose(f);
    S.scale = clampi(S.scale, 1, 8); S.scanlines = clampi(S.scanlines, 0, 100); S.picture_palette = clampi(S.picture_palette, 0, 3);
    S.saturation = clampi(S.saturation, 0, 200); S.brightness = clampi(S.brightness, -50, 50); S.contrast = clampi(S.contrast, 50, 150);
    S.gamma = clampi(S.gamma, 50, 150); S.volume = clampi(S.volume, 0, 100); S.slot = clampi(S.slot, 1, NSTATE);
    if (S.max_players != 6 && S.max_players != 8) S.max_players = 4;
    for (int p = 0; p < NP; p++) S.player_colour[p] = clampi(S.player_colour[p], 0, nes_colour_count - 1);
}

/* ------------------------------------------------------------------ runtime glue */
static nes_config gCfg = {0, 60000, SAMPLE_RATE};
static SDL_Window *gWin;
static SDL_Renderer *gRen;
static SDL_Texture *gTex, *gTexLined, *gTexOverlay;
static SDL_AudioDeviceID gAudio;
static volatile float gVolume = 1.0f;
static int16_t gLastSample;
static int gPaused, gMenuOpen, gRunning = 1, gFocused = 1;

static void apply_settings(void) {
    nes_set_picture(S.picture_palette, S.saturation, S.brightness, S.contrast, S.gamma);
    for (int p = 0; p < NP; p++) nes_player_colour[p] = S.player_colour[p];
    nes_outline_players = S.outline_players;
    nes_max_players = S.max_players;
    nes_show_boss_bar = S.show_boss_bar;
    nes_no_timer = S.no_timer;
    gCfg.sprite_limit = S.original_flicker;
    gCfg.extra_cycles = S.original_slowdown ? 0 : 60000;
    nes_set_config(&gCfg);
    gVolume = S.volume / 100.0f;
    SDL_ScaleMode m = S.smooth ? SDL_ScaleModeLinear : SDL_ScaleModeNearest;
    if (gTex) SDL_SetTextureScaleMode(gTex, m);
    if (gTexLined) SDL_SetTextureScaleMode(gTexLined, m);
}

static void base_size(int *w, int *h) { *w = S.square_pixels ? 256 : 293; *h = 240; }   /* 8:7 pixels like a TV */

static void apply_window_size(void) {
    if (S.fullscreen) { SDL_SetWindowFullscreen(gWin, SDL_WINDOW_FULLSCREEN_DESKTOP); return; }
    SDL_SetWindowFullscreen(gWin, 0);
    int w, h; base_size(&w, &h);
    SDL_SetWindowSize(gWin, w * S.scale, h * S.scale);
}

static void audio_cb(void *u, Uint8 *stream, int len) {
    int16_t *out = (int16_t *)stream;
    int n = len / 2, got = nes_audio_read(out, n);
    if (got > 0) gLastSample = out[got - 1];
    for (int i = got; i < n; i++) out[i] = gLastSample;    /* underrun: hold the last level rather than click */
    float v = gVolume;
    if (v < 0.999f) for (int i = 0; i < n; i++) out[i] = (int16_t)(out[i] * v);
}

/* ------------------------------------------------------------------ controllers */
static SDL_GameController *gPads[NP];
static SDL_JoystickID gPadId[NP];

static void pads_add(int index) {
    if (!SDL_IsGameController(index)) return;
    SDL_GameController *c = SDL_GameControllerOpen(index);
    if (!c) return;
    SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c));
    for (int i = 0; i < NP; i++) if (gPads[i] && gPadId[i] == id) { SDL_GameControllerClose(c); return; }
    for (int i = 0; i < NP; i++) if (!gPads[i]) { gPads[i] = c; gPadId[i] = id; return; }
    SDL_GameControllerClose(c);
}
static void pads_remove(SDL_JoystickID id) {
    for (int i = 0; i < NP; i++)
        if (gPads[i] && gPadId[i] == id) {
            SDL_GameControllerClose(gPads[i]);
            /* keep the order: later controllers move up, like players picking up the next pad */
            memmove(&gPads[i], &gPads[i + 1], (NP - 1 - i) * sizeof gPads[0]);
            memmove(&gPadId[i], &gPadId[i + 1], (NP - 1 - i) * sizeof gPadId[0]);
            gPads[NP - 1] = NULL;
            return;
        }
}
/* presses shorter than a frame still count: latched until the next game frame runs */
static uint8_t gLatch[NP];
static void latch_key(int sc) {
    for (int p = 0; p < NP; p++) for (int a = 0; a < NACT; a++) for (int k = 0; k < NSLOT; k++)
        if (S.key[p][a][k] == sc) gLatch[p] |= kBit[a];
}
static SDL_GameController *pad_for_player(int p);
static void latch_button(SDL_GameController *c, int b) {
    for (int p = 0; p < NP; p++) {
        if (pad_for_player(p) != c) continue;
        for (int a = 0; a < NACT; a++) for (int k = 0; k < NSLOT; k++)
            if (S.pad[p][a][k] == b + 1) gLatch[p] |= kBit[a];
    }
}
static SDL_GameController *pad_for_player(int p) {
    int c = S.controller_for[p];
    if (c == CTRL_NONE) return NULL;
    if (c == CTRL_AUTO) c = p;
    return c >= 0 && c < NP ? gPads[c] : NULL;
}
static int pad_index_of(SDL_JoystickID id) { for (int i = 0; i < NP; i++) if (gPads[i] && gPadId[i] == id) return i; return -1; }
static int pad_element_down(SDL_GameController *c, int e) {
    if (e >= 1 && e <= SDL_CONTROLLER_BUTTON_MAX) return SDL_GameControllerGetButton(c, (SDL_GameControllerButton)(e - 1));
    if (e >= 32) {
        int v = SDL_GameControllerGetAxis(c, (SDL_GameControllerAxis)((e - 32) / 2));
        return (e & 1) ? v > 16000 : v < -16000;
    }
    return 0;
}
static const char *pad_label(int e) {
    static const char *const b[] = {"A (bottom)", "B (right)", "X (left)", "Y (top)", "Back", "Guide", "Start", "L3",
                                    "R3", "LB", "RB", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Misc", "Paddle 1",
                                    "Paddle 2", "Paddle 3", "Paddle 4", "Touchpad"};
    static const char *const ax[] = {"LStick Left", "LStick Right", "LStick Up", "LStick Down", "RStick Left", "RStick Right",
                                     "RStick Up", "RStick Down", "LT", "LT", "RT", "RT"};
    if (e >= 1 && e <= (int)(sizeof b / sizeof b[0])) return b[e - 1];
    if (e >= 32 && e - 32 < (int)(sizeof ax / sizeof ax[0])) return ax[e - 32];
    return "-";
}
static const char *key_label(int sc) {
    if (!sc) return "-";
    const char *n = SDL_GetScancodeName((SDL_Scancode)sc);
    return n && *n ? n : "?";
}

/* ------------------------------------------------------------------ save states */
static void state_path(int slot, const char *ext, char *out, size_t n) { snprintf(out, n, "%sslot%d.%s", gStateDir, slot, ext); }
static uint32_t gThumb[NSTATE + 1][256 * 240];
static int gThumbOk[NSTATE + 1], gStateStage[NSTATE + 1];
static time_t gStateTime[NSTATE + 1];
static char gToast[80];
static Uint32 gToastUntil;

static void toast(const char *msg) { snprintf(gToast, sizeof gToast, "%s", msg); gToastUntil = SDL_GetTicks() + 2000; }

static void state_refresh(int slot) {
    char p[1200];
    struct stat st;
    state_path(slot, "state", p, sizeof p);
    gThumbOk[slot] = 0; gStateTime[slot] = 0; gStateStage[slot] = 0;
    if (stat(p, &st) != 0) return;
    gStateTime[slot] = st.st_mtime;
    state_path(slot, "txt", p, sizeof p);
    FILE *f = fopen(p, "r");
    if (f) { if (fscanf(f, "stage=%d", &gStateStage[slot]) != 1) gStateStage[slot] = 0; fclose(f); }
    state_path(slot, "bmp", p, sizeof p);
    SDL_Surface *s = SDL_LoadBMP(p);
    if (s) {
        SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ARGB8888, 0);
        if (c && c->w == 256 && c->h == 240) {
            for (int y = 0; y < 240; y++) memcpy(&gThumb[slot][y * 256], (uint8_t *)c->pixels + y * c->pitch, 1024);
            gThumbOk[slot] = 1;
        }
        if (c) SDL_FreeSurface(c);
        SDL_FreeSurface(s);
    }
}
static void states_refresh(void) { for (int i = 1; i <= NSTATE; i++) state_refresh(i); }

static void state_save(int slot) {
    char p[1200], msg[60];
    size_t n = nes_state_size();
    uint8_t *buf = malloc(n);
    nes_state_save(buf);
    state_path(slot, "state", p, sizeof p);
    FILE *f = fopen(p, "wb");
    int ok = f && fwrite(buf, 1, n, f) == n;
    if (f) fclose(f);
    free(buf);
    if (!ok) { toast("Could not save"); return; }
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(nes_framebuffer, 256, 240, 32, 1024, SDL_PIXELFORMAT_ARGB8888);
    if (s) { state_path(slot, "bmp", p, sizeof p); SDL_SaveBMP(s, p); SDL_FreeSurface(s); }
    state_path(slot, "txt", p, sizeof p);
    if ((f = fopen(p, "w"))) { fprintf(f, "stage=%d\n", nes_peek(0x28) + 1); fclose(f); }
    S.slot = slot;
    settings_save();
    state_refresh(slot);
    snprintf(msg, sizeof msg, "Saved to slot %d", slot);
    toast(msg);
}
static int state_load(int slot) {
    char p[1200], msg[60];
    state_path(slot, "state", p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) { snprintf(msg, sizeof msg, "Slot %d is empty", slot); toast(msg); return 0; }
    size_t n = nes_state_size();
    uint8_t *buf = malloc(n + 1);
    size_t got = fread(buf, 1, n + 1, f);
    fclose(f);
    if (got != n) { free(buf); toast("That save is from a different version"); return 0; }
    nes_state_load(buf);
    free(buf);
    S.slot = slot;
    settings_save();
    snprintf(msg, sizeof msg, "Loaded slot %d", slot);
    toast(msg);
    return 1;
}
static void state_delete(int slot) {
    char p[1200];
    const char *ext[] = {"state", "bmp", "txt"};
    for (int i = 0; i < 3; i++) { state_path(slot, ext[i], p, sizeof p); remove(p); }
    state_refresh(slot);
}

/* ------------------------------------------------------------------ drawing (overlay, 640x480) */
#define OW 640
#define OH 480
static uint32_t gOv[OW * OH];

static void ov_fill(int x, int y, int w, int h, uint32_t c) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < OH; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < OW; i++) gOv[j * OW + i] = c;
}
static void ov_frame(int x, int y, int w, int h, uint32_t c) {
    ov_fill(x, y, w, 1, c); ov_fill(x, y + h - 1, w, 1, c); ov_fill(x, y, 1, h, c); ov_fill(x + w - 1, y, 1, h, c);
}
static int ov_text(int x, int y, const char *s, uint32_t rgb) {
    for (; *s; s++, x += FONT_W) {
        unsigned ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const unsigned char *g = kFont[ch - 32];
        for (int j = 0; j < FONT_H; j++) {
            if (y + j < 0 || y + j >= OH) continue;
            for (int i = 0; i < FONT_W; i++) {
                int a = g[j * FONT_W + i];
                if (!a || x + i < 0 || x + i >= OW) continue;
                uint32_t *d = &gOv[(y + j) * OW + x + i], o = *d;
                int oa = o >> 24;
                /* blend over what's there (the overlay keeps its own alpha) */
                int na = a + oa * (255 - a) / 255;
                uint32_t r = (((rgb >> 16) & 255) * a + ((o >> 16) & 255) * (255 - a)) / 255;
                uint32_t gg = (((rgb >> 8) & 255) * a + ((o >> 8) & 255) * (255 - a)) / 255;
                uint32_t b = ((rgb & 255) * a + (o & 255) * (255 - a)) / 255;
                *d = (uint32_t)na << 24 | r << 16 | gg << 8 | b;
            }
        }
    }
    return x;
}
static void ov_text_c(int cx, int y, const char *s, uint32_t rgb) { ov_text(cx - (int)strlen(s) * FONT_W / 2, y, s, rgb); }
static void ov_pic(int x, int y, int w, int h, const uint32_t *src) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (x + i >= 0 && x + i < OW && y + j >= 0 && y + j < OH)
                gOv[(y + j) * OW + x + i] = 0xFF000000u | src[(j * 240 / h) * 256 + i * 256 / w];
}

/* the FPS counter's 3x5 font, drawn into the game picture */
static void draw_small(uint32_t *buf, int x, int y, const char *s, uint32_t color) {
    static const char *g = "0123456789FPSGAME ";
    static const uint16_t f[] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
                                 0x79A4, 0x7BE4, 0x79CF, 0x796F, 0x2BED, 0x5FED, 0x79A7, 0x0000};
    for (; *s; s++, x += 4) {
        const char *p = strchr(g, *s);
        if (!p) continue;
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 3; c++)
                if (f[p - g] & (1 << (14 - r * 3 - c))) buf[(y + r) * 256 + x + c] = color;
    }
}

/* ------------------------------------------------------------------ the Settings menu */
enum { PG_MAIN, PG_STATES, PG_CONTROLS, PG_PLAYERS, PG_DISPLAY, PG_PICTURE, PG_GAME, PG_COUNT };
static int gPage, gSel, gBindWait, gConfirmDelete;
static int gCtlPlayer, gCtlCol;          /* controls page: player shown, column 0-3 (key1 key2 pad1 pad2) */

static const char *const kMainItems[] = {"Resume", "Save States", "Controls", "Players", "Display", "Picture", "Sound & Game", "Reset Game", "Quit"};
#define NMAIN 9

static const uint32_t C_TEXT = 0xE8E8E8, C_DIM = 0x9A9A9A, C_ACC = 0xFFB040, C_SEL = 0xFFFFFF;

static void menu_open(void) {
    gMenuOpen = 1; gPage = PG_MAIN; gSel = 0; gBindWait = 0; gConfirmDelete = 0;
    states_refresh();
}
static void menu_close(void) { gMenuOpen = 0; gBindWait = 0; settings_save(); }

/* the rows of the option pages: label, value text, and how left/right/enter change it */
typedef struct { char label[48], value[64]; } Row;
static int page_rows(int page, Row *r) {
    int n = 0;
#define ROW(l, ...) do { snprintf(r[n].label, sizeof r[n].label, "%s", l); snprintf(r[n].value, sizeof r[n].value, __VA_ARGS__); n++; } while (0)
    switch (page) {
    case PG_PLAYERS:
        ROW("Players", "%s", S.max_players == 4 ? "Up to 4 (standard)" : S.max_players == 6 ? "Up to 6 (experimental)" : "Up to 8 (experimental)");
        for (int p = 0; p < NP; p++) { char l[20]; sprintf(l, "Player %d colour", p + 1); ROW(l, "%s", nes_colour_names[S.player_colour[p]]); }
        ROW("Outline players", "%s", S.outline_players ? "On" : "Off");
        break;
    case PG_DISPLAY:
        ROW("Full screen", "%s", S.fullscreen ? "On" : "Off");
        ROW("Window size", "%dx", S.scale);
        ROW("Pixel shape", "%s", S.square_pixels ? "Square pixels" : "8:7 like a TV");
        ROW("Boss health bar", "%s", S.show_boss_bar ? "On" : "Off");
        ROW("FPS counter", "%s", S.show_fps ? "On" : "Off");
        break;
    case PG_PICTURE: {
        int pr = preset_current();
        ROW("Preset", "%s", pr >= 0 ? kPresets[pr].name : "Custom");
        ROW("Colours", "%s", kPaletteNames[S.picture_palette]);
        ROW("Saturation", "%d%%", S.saturation);
        ROW("Brightness", "%+d", S.brightness);
        ROW("Contrast", "%d%%", S.contrast);
        ROW("Gamma", "%d%%", S.gamma);
        ROW("Scanlines", "%d%%", S.scanlines);
        ROW("Smoothing", "%s", S.smooth ? "Smooth" : "Sharp pixels");
        break;
    }
    case PG_GAME:
        ROW("Volume", "%d%%", S.volume);
        ROW("Original sprite flicker", "%s", S.original_flicker ? "On" : "Off");
        ROW("Original slowdown", "%s", S.original_slowdown ? "On" : "Off");
        ROW("No time limit", "%s", S.no_timer ? "On" : "Off");
        break;
    }
#undef ROW
    return n;
}

static void page_change(int page, int row, int dir) {
    int changed_window = 0;
    switch (page) {
    case PG_PLAYERS:
        if (row == 0) S.max_players = dir > 0 ? (S.max_players == 4 ? 6 : S.max_players == 6 ? 8 : 4) : (S.max_players == 8 ? 6 : S.max_players == 6 ? 4 : 8);
        else if (row <= NP) S.player_colour[row - 1] = (S.player_colour[row - 1] + dir + nes_colour_count) % nes_colour_count;
        else S.outline_players = !S.outline_players;
        break;
    case PG_DISPLAY:
        if (row == 0) { S.fullscreen = !S.fullscreen; changed_window = 1; }
        if (row == 1) { S.scale = clampi(S.scale + dir, 1, 8); S.fullscreen = 0; changed_window = 1; }
        if (row == 2) { S.square_pixels = !S.square_pixels; changed_window = 1; }
        if (row == 3) S.show_boss_bar = !S.show_boss_bar;
        if (row == 4) S.show_fps = !S.show_fps;
        break;
    case PG_PICTURE:
        if (row == 0) { int p = preset_current(); p = p < 0 ? (dir > 0 ? 0 : NPRESET - 1) : (p + dir + NPRESET) % NPRESET; preset_apply(p); }
        if (row == 1) S.picture_palette = (S.picture_palette + dir + 4) % 4;
        if (row == 2) S.saturation = clampi(S.saturation + dir * 5, 0, 200);
        if (row == 3) S.brightness = clampi(S.brightness + dir, -50, 50);
        if (row == 4) S.contrast = clampi(S.contrast + dir * 5, 50, 150);
        if (row == 5) S.gamma = clampi(S.gamma + dir * 5, 50, 150);
        if (row == 6) S.scanlines = clampi(S.scanlines + dir * 5, 0, 100);
        if (row == 7) S.smooth = !S.smooth;
        break;
    case PG_GAME:
        if (row == 0) S.volume = clampi(S.volume + dir * 5, 0, 100);
        if (row == 1) S.original_flicker = !S.original_flicker;
        if (row == 2) S.original_slowdown = !S.original_slowdown;
        if (row == 3) S.no_timer = !S.no_timer;
        break;
    }
    apply_settings();
    if (changed_window) apply_window_size();
}

static const char *const kPageTitle[PG_COUNT] = {"Settings", "Save States", "Controls", "Players", "Display", "Picture", "Sound & Game"};

/* controls page rows: 0 = player, 1 = controller, 2..9 = actions, 10 = restore defaults */
#define CTL_ROWS (2 + NACT + 1)

static void draw_menu(void) {
    for (int i = 0; i < OW * OH; i++) gOv[i] = 0xC8000000u;
    int px = 40, py = 30, pw = OW - 80, ph = OH - 60;
    ov_fill(px, py, pw, ph, 0xF01C1C22u);
    ov_frame(px, py, pw, ph, 0xFF505060u);
    ov_text_c(OW / 2, py + 10, kPageTitle[gPage], C_ACC);
    ov_fill(px + 20, py + 34, pw - 40, 1, 0xFF404050u);
    const char *hint = "";
    if (gPage == PG_MAIN) {
        for (int i = 0; i < NMAIN; i++) {
            int y = py + 56 + i * 34;
            if (i == gSel) ov_fill(OW / 2 - 120, y - 6, 240, 30, 0xFF3A3A48u);
            ov_text_c(OW / 2, y, kMainItems[i], i == gSel ? C_SEL : C_TEXT);
        }
        hint = "Arrows/D-pad: move   Enter/A: choose   Esc/B: back to the game";
    } else if (gPage == PG_STATES) {
        for (int i = 0; i < NSTATE; i++) {
            int slot = i + 1, cx = px + 14 + (i % 3) * 188, cy = py + 46 + (i / 3) * 112;
            int sel = i == gSel;
            ov_fill(cx, cy, 180, 104, sel ? 0xFF34344Au : 0xFF26262Eu);
            ov_frame(cx, cy, 180, 104, sel ? 0xFF000000u | C_ACC : (slot == S.slot ? 0xFF7090C0u : 0xFF3C3C48u));
            if (gThumbOk[slot]) ov_pic(cx + 6, cy + 8, 96, 90, gThumb[slot]);
            else ov_fill(cx + 6, cy + 8, 96, 90, 0xFF000000u);
            char t[40];
            snprintf(t, sizeof t, "Slot %d", slot);
            ov_text(cx + 108, cy + 8, t, slot == S.slot ? C_ACC : C_TEXT);
            if (gStateTime[slot]) {
                struct tm *tm = localtime(&gStateTime[slot]);
                if (gStateStage[slot]) { snprintf(t, sizeof t, "Stage %02d", gStateStage[slot]); ov_text(cx + 108, cy + 30, t, C_TEXT); }
                strftime(t, sizeof t, "%b %d", tm); ov_text(cx + 108, cy + 52, t, C_DIM);
                strftime(t, sizeof t, "%H:%M", tm); ov_text(cx + 108, cy + 72, t, C_DIM);
            } else ov_text(cx + 108, cy + 30, "Empty", C_DIM);
        }
        hint = gConfirmDelete ? "Press Delete (or Y) again to delete this save" : "Enter/A: load   S/X: save here   Delete/Y: delete   Esc/B: back";
    } else if (gPage == PG_CONTROLS) {
        char t[80];
        int y = py + 48;
        if (gSel == 0) ov_fill(px + 16, y - 4, pw - 32, 24, 0xFF3A3A48u);
        snprintf(t, sizeof t, "<  Player %d  >", gCtlPlayer + 1);
        ov_text(px + 24, y, "Player", C_TEXT); ov_text(px + 200, y, t, gSel == 0 ? C_SEL : C_TEXT);
        y += 26;
        if (gSel == 1) ov_fill(px + 16, y - 4, pw - 32, 24, 0xFF3A3A48u);
        int cf = S.controller_for[gCtlPlayer];
        if (cf == CTRL_NONE) snprintf(t, sizeof t, "None (keyboard only)");
        else {
            int idx = cf == CTRL_AUTO ? gCtlPlayer : cf;
            const char *nm = idx < NP && gPads[idx] ? SDL_GameControllerName(gPads[idx]) : NULL;
            if (cf == CTRL_AUTO) snprintf(t, sizeof t, "Auto: %s", nm ? nm : "controller not connected");
            else snprintf(t, sizeof t, "Controller %d: %s", cf + 1, nm ? nm : "not connected");
        }
        t[46] = 0;
        ov_text(px + 24, y, "Controller", C_TEXT); ov_text(px + 200, y, t, gSel == 1 ? C_SEL : C_TEXT);
        y += 32;
        static const int colx[4] = {128, 230, 336, 450}, colw[4] = {96, 96, 108, 108};
        ov_text(px + 128, y, "Keyboard", C_ACC); ov_text(px + 336, y, "Controller", C_ACC);
        y += 22;
        for (int a = 0; a < NACT; a++, y += 26) {
            ov_text(px + 24, y, kActName[a], C_TEXT);
            for (int c = 0; c < 4; c++) {
                int x = px + colx[c], hot = gSel == 2 + a && gCtlCol == c;
                ov_fill(x - 4, y - 4, colw[c], 24, hot ? (gBindWait ? 0xFF805020u : 0xFF4A4A60u) : 0xFF2A2A34u);
                const char *v = gBindWait && hot ? "press..." : c < 2 ? key_label(S.key[gCtlPlayer][a][c]) : pad_label(S.pad[gCtlPlayer][a][c - 2]);
                char vv[16]; snprintf(vv, (size_t)(colw[c] - 4) / FONT_W + 1, "%s", v);
                ov_text(x, y, vv, hot ? C_SEL : C_TEXT);
            }
        }
        y += 4;
        if (gSel == CTL_ROWS - 1) ov_fill(px + 16, y - 4, pw - 32, 24, 0xFF3A3A48u);
        ov_text(px + 24, y, "Restore this player's defaults", gSel == CTL_ROWS - 1 ? C_SEL : C_TEXT);
        hint = gBindWait ? "Press a key or controller button   Esc: cancel   Backspace: clear"
                         : "Enter/A: change   Backspace: clear   Esc/B: back";
    } else {
        Row r[16];
        int n = page_rows(gPage, r);
        int step = n > 8 ? 28 : 36;
        for (int i = 0; i < n; i++) {
            int y = py + 56 + i * step;
            if (i == gSel) ov_fill(px + 16, y - 6, pw - 32, step - 4, 0xFF3A3A48u);
            ov_text(px + 30, y, r[i].label, i == gSel ? C_SEL : C_TEXT);
            char v[80]; snprintf(v, sizeof v, "<  %s  >", r[i].value);
            int vx = ov_text(px + 300, y, v, i == gSel ? C_SEL : C_TEXT);
            if (gPage == PG_PLAYERS && i >= 1 && i <= NP) {
                uint32_t c = nes_colour_rgb(S.player_colour[i - 1]);
                ov_fill(vx + 10, y + 2, 28, 14, 0xFF000000u | c);
            }
        }
        if (gPage == PG_PLAYERS) ov_text(px + 30, py + ph - 70, "Players 5-8 only join in the 6 and 8 player modes.", C_DIM);
        hint = "Left/Right: change   Esc/B: back";
    }
    ov_fill(px + 20, py + ph - 40, pw - 40, 1, 0xFF404050u);
    ov_text_c(OW / 2, py + ph - 30, hint, C_DIM);
}

static void menu_back(void) {
    gConfirmDelete = 0;
    if (gPage == PG_MAIN) { menu_close(); return; }
    static const int back_sel[PG_COUNT] = {0, 1, 2, 3, 4, 5, 6};
    gSel = back_sel[gPage]; gPage = PG_MAIN;
}

static int page_count(int page) {
    Row r[16];
    if (page == PG_MAIN) return NMAIN;
    if (page == PG_STATES) return NSTATE;
    if (page == PG_CONTROLS) return CTL_ROWS;
    return page_rows(page, r);
}

/* menu navigation: dx/dy move, ok, back, and the save-state extras */
enum { M_UP, M_DOWN, M_LEFT, M_RIGHT, M_OK, M_BACK, M_SAVE, M_DELETE, M_CLEAR };
static void menu_input(int m) {
    int n = page_count(gPage);
    if (m != M_DELETE) gConfirmDelete = 0;
    if (gPage == PG_STATES) {
        int slot = gSel + 1;
        switch (m) {
        case M_UP: if (gSel >= 3) gSel -= 3; break;
        case M_DOWN: if (gSel < 6) gSel += 3; break;
        case M_LEFT: if (gSel % 3) gSel--; break;
        case M_RIGHT: if (gSel % 3 < 2) gSel++; break;
        case M_OK: if (state_load(slot)) menu_close(); break;
        case M_SAVE: state_save(slot); break;
        case M_DELETE:
            if (!gStateTime[slot]) break;
            if (gConfirmDelete) { state_delete(slot); gConfirmDelete = 0; toast("Save deleted"); } else gConfirmDelete = 1;
            break;
        case M_BACK: menu_back(); break;
        }
        return;
    }
    switch (m) {
    case M_UP: gSel = (gSel + n - 1) % n; return;
    case M_DOWN: gSel = (gSel + 1) % n; return;
    case M_BACK: menu_back(); return;
    }
    if (gPage == PG_MAIN) {
        if (m != M_OK) return;
        switch (gSel) {
        case 0: menu_close(); break;
        case 7: nes_reset(); menu_close(); toast("Game reset"); break;
        case 8: gRunning = 0; break;
        default: gPage = gSel; gSel = 0; gCtlCol = 0; if (gPage == PG_STATES) { gSel = S.slot - 1; states_refresh(); }
        }
        return;
    }
    if (gPage == PG_CONTROLS) {
        int p = gCtlPlayer;
        if (gSel == 0 && (m == M_LEFT || m == M_RIGHT || m == M_OK)) gCtlPlayer = (gCtlPlayer + (m == M_LEFT ? NP - 1 : 1)) % NP;
        else if (gSel == 1 && (m == M_LEFT || m == M_RIGHT || m == M_OK)) {
            /* none, auto, controller 1-8 */
            int v = S.controller_for[p] + 2;                 /* 0 none, 1 auto, 2.. pads */
            v = (v + (m == M_LEFT ? 9 : 1)) % 10;
            S.controller_for[p] = v - 2;
        } else if (gSel >= 2 && gSel < 2 + NACT) {
            if (m == M_LEFT) gCtlCol = (gCtlCol + 3) % 4;
            if (m == M_RIGHT) gCtlCol = (gCtlCol + 1) % 4;
            if (m == M_OK) gBindWait = 1;
            if (m == M_CLEAR) {
                if (gCtlCol < 2) S.key[p][gSel - 2][gCtlCol] = 0; else S.pad[p][gSel - 2][gCtlCol - 2] = 0;
            }
        } else if (gSel == CTL_ROWS - 1 && m == M_OK) { defaults_for_player(p); toast("Defaults restored"); }
        return;
    }
    if (m == M_LEFT) page_change(gPage, gSel, -1);
    if (m == M_RIGHT || m == M_OK) page_change(gPage, gSel, 1);
}

/* a key or button pressed while the Controls page waits for one */
static void bind_key(int sc) {
    int a = gSel - 2;
    if (gCtlCol < 2) {
        for (int k = 0; k < NSLOT; k++) if (k != gCtlCol && S.key[gCtlPlayer][a][k] == sc) S.key[gCtlPlayer][a][k] = 0;
        S.key[gCtlPlayer][a][gCtlCol] = sc;
        gBindWait = 0;
    }
}
static void bind_pad(int e) {
    int a = gSel - 2;
    if (gCtlCol >= 2) {
        for (int k = 0; k < NSLOT; k++) if (k != gCtlCol - 2 && S.pad[gCtlPlayer][a][k] == e) S.pad[gCtlPlayer][a][k] = 0;
        S.pad[gCtlPlayer][a][gCtlCol - 2] = e;
        gBindWait = 0;
    }
}

/* ------------------------------------------------------------------ presenting */
static int gFpsShown, gFpsGame, gShownCount, gGameCount;
static Uint64 gFpsStart;

static void present(void) {
    static uint32_t shown[256 * 240], lined[256 * 480];
    const uint32_t *frame = nes_framebuffer;
    Uint64 now = SDL_GetPerformanceCounter(), hz = SDL_GetPerformanceFrequency();
    gShownCount++;
    if (now - gFpsStart >= hz) {
        double s = (double)(now - gFpsStart) / hz;
        gFpsShown = (int)(gShownCount / s + 0.5); gFpsGame = (int)(gGameCount / s + 0.5);
        gShownCount = gGameCount = 0; gFpsStart = now;
    }
    if (S.show_fps) {
        memcpy(shown, nes_framebuffer, sizeof shown);
        char t[40];
        snprintf(t, sizeof t, "%d FPS  GAME %d", gFpsShown, gFpsGame);
        int w = (int)strlen(t) * 4 + 3;
        for (int y = 0; y < 8; y++) for (int x = 0; x < w; x++) shown[y * 256 + 1 + x] = 0xFF000000u;
        draw_small(shown, 3, 1, t, gFpsGame < 58 ? 0xFFFF5040u : 0xFFFFFFFFu);
        frame = shown;
    }
    SDL_Texture *tex = gTex;
    if (S.scanlines > 0) {
        uint32_t keep = (uint32_t)(256 - S.scanlines * 256 / 100 * 7 / 10);
        for (int y = 0; y < 240; y++) {
            const uint32_t *src = frame + y * 256;
            uint32_t *a = lined + y * 512, *b = a + 256;
            memcpy(a, src, 1024);
            for (int x = 0; x < 256; x++) {
                uint32_t c = src[x];
                b[x] = 0xFF000000u | ((((c >> 16) & 0xFF) * keep >> 8) << 16) | ((((c >> 8) & 0xFF) * keep >> 8) << 8) | (((c & 0xFF) * keep) >> 8);
            }
        }
        SDL_UpdateTexture(gTexLined, NULL, lined, 1024);
        tex = gTexLined;
    } else SDL_UpdateTexture(gTex, NULL, frame, 1024);

    int ww, wh, bw, bh;
    SDL_GetRendererOutputSize(gRen, &ww, &wh);
    base_size(&bw, &bh);
    SDL_Rect dst;
    if ((double)ww / wh > (double)bw / bh) { dst.h = wh; dst.w = (int)((double)wh * bw / bh + 0.5); }
    else { dst.w = ww; dst.h = (int)((double)ww * bh / bw + 0.5); }
    dst.x = (ww - dst.w) / 2; dst.y = (wh - dst.h) / 2;
    SDL_SetRenderDrawColor(gRen, 0, 0, 0, 255);
    SDL_RenderClear(gRen);
    SDL_RenderCopy(gRen, tex, NULL, &dst);
    int toast_on = gToast[0] && SDL_GetTicks() < gToastUntil;
    if (gMenuOpen || toast_on || gPaused) {
        if (gMenuOpen) draw_menu();
        else memset(gOv, 0, sizeof gOv);
        if (gPaused && !gMenuOpen) { ov_fill(OW / 2 - 70, OH / 2 - 20, 140, 40, 0xC0000000u); ov_text_c(OW / 2, OH / 2 - 9, "Paused", C_SEL); }
        if (toast_on) {
            int w = (int)strlen(gToast) * FONT_W + 24;
            ov_fill(OW / 2 - w / 2, 8, w, 30, 0xE0202028u);
            ov_text_c(OW / 2, 14, gToast, C_ACC);
        }
        SDL_UpdateTexture(gTexOverlay, NULL, gOv, OW * 4);
        SDL_RenderCopy(gRen, gTexOverlay, NULL, &dst);
    }
    SDL_RenderPresent(gRen);
}

static void count_game_frame(void) {
    static int last = -1;
    int f = nes_peek(0x1A);
    if (f != last) gGameCount++;
    last = f;
}

/* ------------------------------------------------------------------ files */
static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 4 << 20) { fclose(f); return NULL; }
    uint8_t *b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define MKDIR(p) _mkdir(p)
#else
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

/* ------------------------------------------------------------------ main */
int main(int argc, char **argv) {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    char *pref = SDL_GetPrefPath(NULL, "Multivania");
    snprintf(gPrefDir, sizeof gPrefDir, "%s", pref ? pref : "./");
    SDL_free(pref);
    snprintf(gStateDir, sizeof gStateDir, "%sStates/", gPrefDir);
    MKDIR(gStateDir);
    snprintf(gIniPath, sizeof gIniPath, "%ssettings.ini", gPrefDir);
    /* earlier builds kept their files in a "Castlevania Port" folder beside this one: move
       its settings and save states over the first time (the old folder is left as it is) */
    {
        char old[1200], from[1300], to[1300];
        snprintf(old, sizeof old, "%s", gPrefDir);
        size_t L = strlen(old);
        if (L) old[--L] = 0;                                      /* drop the trailing separator */
        char *sep = strrchr(old, '/'), *bs = strrchr(old, '\\');
        if (bs > sep) sep = bs;
        struct stat st;
        if (sep && stat(gIniPath, &st) != 0) {
            char c = *sep;
            snprintf(sep + 1, sizeof old - (size_t)(sep + 1 - old), "Castlevania Port%c", c);
            snprintf(from, sizeof from, "%ssettings.ini", old); rename(from, gIniPath);
            snprintf(from, sizeof from, "%sStates", old);
            snprintf(to, sizeof to, "%sStates", gPrefDir);
            if (stat(from, &st) == 0) { rmdir(to); rename(from, to); }
        }
    }

    /* the ROM: given on the command line, or cv.nes next to the program */
    char *base = SDL_GetBasePath();
    char cand[4][1200];
    int nc = 0;
    if (argc > 1) snprintf(cand[nc++], 1200, "%s", argv[1]);
    snprintf(cand[nc++], 1200, "%scv.nes", base ? base : "");
    snprintf(cand[nc++], 1200, "%srom/cv.nes", base ? base : "");
    snprintf(cand[nc++], 1200, "%scv.nes", gPrefDir);
    SDL_free(base);
    size_t romlen = 0;
    uint8_t *rom = NULL;
    for (int i = 0; i < nc && !rom; i++) rom = read_file(cand[i], &romlen);

    settings_load();
    gCfg.sprite_limit = S.original_flicker;
    gCfg.extra_cycles = S.original_slowdown ? 0 : 60000;
    const char *err = rom ? nes_load(rom, romlen, &gCfg) : "cv.nes was not found. Put your ROM, named cv.nes, in the same folder as this program (see the README).";
    if (err) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Multivania could not start", err, NULL);
        return 1;
    }

    int bw, bh;
    base_size(&bw, &bh);
    gWin = SDL_CreateWindow("Multivania", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, bw * S.scale, bh * S.scale,
                            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!gWin) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Multivania", SDL_GetError(), NULL); return 1; }
    SDL_SetWindowMinimumSize(gWin, 256, 240);
    gRen = SDL_CreateRenderer(gWin, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!gRen) gRen = SDL_CreateRenderer(gWin, -1, 0);
    SDL_RendererInfo ri;
    SDL_GetRendererInfo(gRen, &ri);
    int vsync = (ri.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
    gTex = SDL_CreateTexture(gRen, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 240);
    gTexLined = SDL_CreateTexture(gRen, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 480);
    gTexOverlay = SDL_CreateTexture(gRen, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, OW, OH);
    SDL_SetTextureBlendMode(gTexOverlay, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(gTexOverlay, SDL_ScaleModeLinear);
    apply_settings();
    if (S.fullscreen) apply_window_size();

    SDL_AudioSpec want = {0}, have;
    want.freq = SAMPLE_RATE; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 512; want.callback = audio_cb;
    gAudio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (gAudio) SDL_PauseAudioDevice(gAudio, 0);

    for (int i = 0; i < SDL_NumJoysticks(); i++) pads_add(i);
    gFpsStart = SDL_GetPerformanceCounter();

    double refresh = 60.0;
    SDL_DisplayMode dm;
    if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(gWin), &dm) == 0 && dm.refresh_rate > 0) refresh = dm.refresh_rate;
    Uint64 hz = SDL_GetPerformanceFrequency(), last = SDL_GetPerformanceCounter();
    double accum = 0;
    int guide_combo = 0;

    while (gRunning) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: gRunning = 0; break;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) gFocused = 0;
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) gFocused = 1;
                if (e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED &&
                    SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(gWin), &dm) == 0 && dm.refresh_rate > 0) refresh = dm.refresh_rate;
                break;
            case SDL_CONTROLLERDEVICEADDED: pads_add(e.cdevice.which); break;
            case SDL_CONTROLLERDEVICEREMOVED: pads_remove(e.cdevice.which); break;
            case SDL_KEYDOWN: {
                SDL_Scancode sc = e.key.keysym.scancode;
                int alt = (e.key.keysym.mod & KMOD_ALT) != 0;
                if ((sc == SDL_SCANCODE_RETURN && alt) || sc == SDL_SCANCODE_F11) {
                    if (!e.key.repeat) { S.fullscreen = !S.fullscreen; apply_window_size(); settings_save(); }
                    break;
                }
                if (gMenuOpen && gBindWait) {
                    if (sc == SDL_SCANCODE_ESCAPE) gBindWait = 0;
                    else if (sc == SDL_SCANCODE_BACKSPACE || sc == SDL_SCANCODE_DELETE) { gBindWait = 0; menu_input(M_CLEAR); }
                    else if (gCtlCol < 2) bind_key(sc);
                    break;
                }
                if (gMenuOpen) {
                    switch (sc) {
                    case SDL_SCANCODE_UP: menu_input(M_UP); break;
                    case SDL_SCANCODE_DOWN: menu_input(M_DOWN); break;
                    case SDL_SCANCODE_LEFT: menu_input(M_LEFT); break;
                    case SDL_SCANCODE_RIGHT: menu_input(M_RIGHT); break;
                    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: menu_input(M_OK); break;
                    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: menu_input(M_BACK); break;
                    case SDL_SCANCODE_S: menu_input(M_SAVE); break;
                    case SDL_SCANCODE_DELETE: menu_input(gPage == PG_STATES ? M_DELETE : M_CLEAR); break;
                    case SDL_SCANCODE_BACKSPACE: menu_input(gPage == PG_STATES ? M_DELETE : M_CLEAR); break;
                    default: break;
                    }
                    break;
                }
                if (e.key.repeat) break;
                latch_key(sc);
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_F1) menu_open();
                else if (sc == SDL_SCANCODE_F2 || sc == SDL_SCANCODE_PAUSE) gPaused = !gPaused;
                else if (sc == SDL_SCANCODE_F3) { S.show_fps = !S.show_fps; settings_save(); }
                else if (sc == SDL_SCANCODE_F5) state_save(S.slot);
                else if (sc == SDL_SCANCODE_F8 || sc == SDL_SCANCODE_F9) state_load(S.slot);
                else if (sc == SDL_SCANCODE_F6 || sc == SDL_SCANCODE_F7) {
                    char m[40];
                    S.slot = (S.slot - 1 + (sc == SDL_SCANCODE_F7 ? 1 : NSTATE - 1)) % NSTATE + 1;
                    snprintf(m, sizeof m, "Slot %d", S.slot); toast(m);
                }
                break;
            }
            case SDL_CONTROLLERBUTTONDOWN: {
                int b = e.cbutton.button;
                if (gMenuOpen && gBindWait) { if (gCtlCol >= 2) bind_pad(b + 1); break; }
                if (gMenuOpen) {
                    switch (b) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: menu_input(M_UP); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menu_input(M_DOWN); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: menu_input(M_LEFT); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: menu_input(M_RIGHT); break;
                    case SDL_CONTROLLER_BUTTON_A: menu_input(M_OK); break;
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_GUIDE: menu_input(M_BACK); break;
                    case SDL_CONTROLLER_BUTTON_X: menu_input(M_SAVE); break;
                    case SDL_CONTROLLER_BUTTON_Y: menu_input(gPage == PG_STATES ? M_DELETE : M_CLEAR); break;
                    }
                    break;
                }
                /* the Guide button, or Back + Start together, opens Settings */
                SDL_GameController *c = SDL_GameControllerFromInstanceID(e.cbutton.which);
                if (c) latch_button(c, b);
                if (b == SDL_CONTROLLER_BUTTON_GUIDE ||
                    (c && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK) && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_START)))
                    guide_combo = 1;
                break;
            }
            case SDL_CONTROLLERAXISMOTION:
                if (gMenuOpen && gBindWait && gCtlCol >= 2 && pad_index_of(e.caxis.which) >= 0) {
                    int v = e.caxis.value, ax = e.caxis.axis;
                    if (v > 24000) bind_pad(PAD_AX(ax, 1));
                    else if (v < -24000 && ax != SDL_CONTROLLER_AXIS_TRIGGERLEFT && ax != SDL_CONTROLLER_AXIS_TRIGGERRIGHT) bind_pad(PAD_AX(ax, 0));
                } else if (gMenuOpen && !gBindWait && (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY || e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)) {
                    /* the left stick also moves around the menu, one step per push */
                    static int held[2];
                    int i = e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY, v = e.caxis.value;
                    int dir = v > 24000 ? 1 : v < -24000 ? -1 : 0;
                    if (dir && !held[i]) menu_input(i ? (dir > 0 ? M_DOWN : M_UP) : (dir > 0 ? M_RIGHT : M_LEFT));
                    if (abs(v) < 12000) held[i] = 0; else if (dir) held[i] = 1;
                }
                break;
            case SDL_DROPFILE: SDL_free(e.drop.file); break;
            }
        }
        if (guide_combo) { guide_combo = 0; if (!gMenuOpen) menu_open(); }

        /* how many game frames to run */
        Uint64 now = SDL_GetPerformanceCounter();
        double dt = (double)(now - last) / hz;
        last = now;
        /* a driver that claims vsync but doesn't wait would run the game too fast: check */
        static double avg = 1.0 / 60;
        avg += (dt - avg) * 0.05;
        if (vsync && avg < 1.0 / 75) { vsync = 0; accum = 0; }
        int frames;
        int stopped = gMenuOpen || gPaused || !gFocused;
        if (stopped) { frames = 0; accum = 0; }
        else if (vsync && refresh > 58.5 && refresh < 61.5) frames = 1;    /* one game frame per refresh: the smoothest */
        else {
            accum += dt * 60.0988;
            if (accum > 4) accum = 4;
            frames = (int)accum; accum -= frames;
        }
        if (frames > 0) {
            const Uint8 *ks = SDL_GetKeyboardState(NULL);
            for (int p = 0; p < NP; p++) {
                uint8_t b = gLatch[p];
                gLatch[p] = 0;
                SDL_GameController *c = pad_for_player(p);
                for (int a = 0; a < NACT; a++)
                    for (int k = 0; k < NSLOT; k++) {
                        if (S.key[p][a][k] && ks[S.key[p][a][k]]) b |= kBit[a];
                        if (c && S.pad[p][a][k] && pad_element_down(c, S.pad[p][a][k])) b |= kBit[a];
                    }
                nes_set_buttons(p, b);
            }
            for (int i = 0; i < frames; i++) { nes_run_frame(); count_game_frame(); }
        }
        double fill = nes_audio_available();
        double adj = 1.0 + 0.005 * ((fill - AUDIO_TARGET) / AUDIO_TARGET);
        nes_audio_rate_adjust(adj < 0.995 ? 0.995 : adj > 1.005 ? 1.005 : adj);
        present();
        if (!vsync || stopped) SDL_Delay(stopped ? 16 : 1);
    }
    settings_save();
    if (gAudio) SDL_CloseAudioDevice(gAudio);
    SDL_Quit();
    return 0;
}
