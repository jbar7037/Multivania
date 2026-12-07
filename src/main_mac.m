/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
// Multivania: the native macOS front end: AppKit window, Core Animation
// presentation locked to the display refresh, Core Audio output, keyboard and
// game controllers. No third-party libraries.
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreVideo/CoreVideo.h>
#import <GameController/GameController.h>
#include "nes.h"
#import "settings_mac.h"

BOOL prefs_window_visible(void);
void prefs_show(void);

#define SAMPLE_RATE 48000
#define AUDIO_TARGET 1600   /* samples kept queued (~33 ms) */

static nes_config gCfg = {0, 60000, SAMPLE_RATE};
static uint8_t gKeys[NPLAYERS];          /* each player's keyboard buttons (was [4]: players 5-8 wrote past it) */
static AudioComponentInstance gAudio;
static int16_t gLastSample;
static float gVolume = 1.0f;

// ------------------------------------------------------------------ audio
static OSStatus render_cb(void *ref, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts,
                          UInt32 bus, UInt32 frames, AudioBufferList *io) {
    float *out = (float *)io->mBuffers[0].mData;
    int16_t tmp[4096];
    UInt32 done = 0;
    while (done < frames) {
        int want = (int)MIN(frames - done, 4096u);
        int got = nes_audio_read(tmp, want);
        for (int i = 0; i < got; i++) out[done + i] = tmp[i] / 32768.0f * gVolume;
        if (got > 0) gLastSample = tmp[got - 1];
        if (got < want) {   // underrun: hold the last level rather than click
            for (int i = got; i < want; i++) out[done + i] = gLastSample / 32768.0f * gVolume;
        }
        done += (UInt32)want;
    }
    return noErr;
}

static void audio_start(void) {
    AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent comp = AudioComponentFindNext(NULL, &d);
    if (!comp || AudioComponentInstanceNew(comp, &gAudio)) return;
    AudioStreamBasicDescription f = {0};
    f.mSampleRate = SAMPLE_RATE;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    f.mChannelsPerFrame = 1; f.mFramesPerPacket = 1; f.mBitsPerChannel = 32;
    f.mBytesPerFrame = 4; f.mBytesPerPacket = 4;
    AudioUnitSetProperty(gAudio, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f);
    AURenderCallbackStruct cb = {render_cb, NULL};
    AudioUnitSetProperty(gAudio, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
    AudioUnitInitialize(gAudio);
    AudioOutputUnitStart(gAudio);
}

// ------------------------------------------------------------------ input
/* every binding for this key code, on every player */
static void count_game_frame(void);
static void key_event(int code, BOOL down) {
    for (int p = 0; p < NPLAYERS; p++)
        for (int a = 0; a < ACT_COUNT; a++)
            for (int k = 0; k < NSLOTS; k++)
                if (gSettings.key[p][a][k] == code) {
                    if (down) gKeys[p] |= kActionBit[a]; else gKeys[p] &= (uint8_t)~kActionBit[a];
                }
}

/* device-dependent modifier bits, so left and right Shift/Control/Option can be told apart */
static BOOL modifier_down(int code, NSEventModifierFlags f) {
    switch (code) {
    case 56: return (f & 0x00000002) != 0;   /* left shift */
    case 60: return (f & 0x00000004) != 0;   /* right shift */
    case 59: return (f & 0x00000001) != 0;   /* left control */
    case 62: return (f & 0x00002000) != 0;   /* right control */
    case 58: return (f & 0x00000020) != 0;   /* left option */
    case 61: return (f & 0x00000040) != 0;   /* right option */
    }
    return NO;
}

// ------------------------------------------------------------------ view
@interface GameView : NSView
@end
@implementation GameView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isFlipped { return YES; }
- (void)keyDown:(NSEvent *)e {
    if (e.modifierFlags & NSEventModifierFlagCommand) { [super keyDown:e]; return; }
    if ((e.keyCode == 53 || e.keyCode == 122) && !e.isARepeat) { prefs_show(); return; }   /* Esc or F1: Settings */
    key_event(e.keyCode, YES);
}
- (void)keyUp:(NSEvent *)e { key_event(e.keyCode, NO); }
- (void)flagsChanged:(NSEvent *)e { key_event(e.keyCode, modifier_down(e.keyCode, e.modifierFlags)); }
@end

// ------------------------------------------------------------------ app
@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate>
@property (strong) NSWindow *window;
@property (strong) GameView *view;
- (void)tick;
- (void)settingsChanged;
- (NSString *)slotPath:(int)slot ext:(NSString *)ext;
- (void)saveSlot:(int)slot;
- (void)loadSlot:(int)slot;
- (void)refreshSlotMenus;
- (void)applyWindowSize;
@end

static CVDisplayLinkRef gLink;
static double gRefresh = 60.0;
static volatile int32_t gPendingTicks;
static double gAccum;
static CGColorSpaceRef gSpace;
static NSString *gStateDir;             /* ~/Library/Application Support/Multivania/States */
static int gSlot = 1;                     /* the slot Quick Save / Quick Load use */
static NSMenu *gSaveMenu, *gLoadMenu;
#define NSLOTS_STATE 9
static BOOL gPaused;

static CVReturn link_cb(CVDisplayLinkRef l, const CVTimeStamp *now, const CVTimeStamp *out,
                        CVOptionFlags fi, CVOptionFlags *fo, void *ctx) {
    if (__atomic_fetch_add(&gPendingTicks, 1, __ATOMIC_ACQ_REL) == 0) {
        AppDelegate *d = (__bridge AppDelegate *)ctx;
        dispatch_async(dispatch_get_main_queue(), ^{ [d tick]; });
    }
    return kCVReturnSuccess;
}

@implementation AppDelegate
- (void)tick {
    int32_t n = __atomic_exchange_n(&gPendingTicks, 0, __ATOMIC_ACQ_REL);
    if (n < 1) n = 1;
    if (prefs_window_visible()) { gAccum = 0; memset(gKeys, 0, sizeof gKeys); return; }   /* paused while Preferences is open */
    if (gPaused || !self.window.isKeyWindow) {
        // don't let time pile up while in the background
        gAccum = 0;
        if (!gPaused && !self.window.isKeyWindow) memset(gKeys, 0, sizeof gKeys);
        if (gPaused) return;
    }
    // one game frame per display refresh on a ~60 Hz screen (the smoothest possible);
    // on other refresh rates, step by elapsed time
    int frames;
    if (fabs(gRefresh - 60.0) < 1.5) frames = 1;
    else {
        gAccum += n * (60.0988 / gRefresh);
        frames = (int)gAccum; gAccum -= frames;
        if (frames > 3) frames = 3;
    }
    // each player's keyboard keys plus their assigned controller (see Preferences)
    for (int i = 0; i < NPLAYERS; i++) nes_set_buttons(i, (uint8_t)(gKeys[i] | pad_buttons_for_player(i)));
    for (int i = 0; i < frames; i++) { nes_run_frame(); count_game_frame(); }
    // keep the audio queue at a steady fill by nudging the resampler (<0.5%)
    double fill = nes_audio_available();
    double adj = 1.0 + 0.005 * ((fill - AUDIO_TARGET) / AUDIO_TARGET);
    if (adj < 0.995) adj = 0.995;
    if (adj > 1.005) adj = 1.005;
    nes_audio_rate_adjust(adj);
    if (frames > 0) [self present];
}

/* a 3x5 pixel font, enough for the FPS counter */
static const char *kGlyphs = "0123456789FPSGAME ";
static const uint16_t kFont[] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,   /* 0-9 */
    0x79A4, 0x7BE4, 0x79CF, 0x796F, 0x2BED, 0x5FED, 0x79A7, 0x0000 };                 /* F P S G A M E space */
static void draw_text(uint32_t *buf, int x, int y, const char *s, uint32_t color) {
    for (; *s; s++, x += 4) {
        const char *g = strchr(kGlyphs, *s);
        if (!g) continue;
        uint16_t bits = kFont[g - kGlyphs];
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 3; c++)
                if (bits & (1 << (14 - r * 3 - c))) buf[(y + r) * 256 + x + c] = color;
    }
}

/* frames shown and game frames per second, measured over each second */
static int gShown, gGameFrames, gFpsShown, gFpsGame;
static double gFpsStart;
static void count_game_frame(void) {
    static int last = -1;
    int f = nes_peek(0x1A);                      /* the game's own frame counter: it skips when the game lags */
    if (f != last) gGameFrames++;
    last = f;
}

- (void)present {
    static uint32_t shown[256 * 240], lined[256 * 480];
    const uint32_t *frame = nes_framebuffer;
    double now = CACurrentMediaTime();
    gShown++;
    if (now - gFpsStart >= 1.0) {
        gFpsShown = (int)lround(gShown / (now - gFpsStart));
        gFpsGame = (int)lround(gGameFrames / (now - gFpsStart));
        gShown = gGameFrames = 0;
        gFpsStart = now;
    }
    if (gSettings.show_fps) {
        memcpy(shown, nes_framebuffer, sizeof shown);
        char t[40];
        snprintf(t, sizeof t, "%d FPS  GAME %d", gFpsShown, gFpsGame);
        int w = (int)strlen(t) * 4 + 3;
        for (int y = 0; y < 8; y++) for (int x = 0; x < w; x++) shown[y * 256 + 1 + x] = 0xFF000000u;
        draw_text(shown, 3, 1, t, gFpsGame < 58 ? 0xFFFF5040u : 0xFFFFFFFFu);
        frame = shown;
    }
    /* the bitmap contexts wrap fixed buffers, so they are made once and reused */
    static CGContextRef cFrame, cShown, cLined;
    const CGBitmapInfo bi = kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little;
    if (!cFrame) {
        cFrame = CGBitmapContextCreate((void *)nes_framebuffer, 256, 240, 8, 256 * 4, gSpace, bi);
        cShown = CGBitmapContextCreate(shown, 256, 240, 8, 256 * 4, gSpace, bi);
        cLined = CGBitmapContextCreate(lined, 256, 480, 8, 256 * 4, gSpace, bi);
    }
    CGContextRef ctx = frame == shown ? cShown : cFrame;
    if (gSettings.scanlines > 0) {
        /* every source line drawn twice, the second one darkened */
        uint32_t keep = (uint32_t)(256 - gSettings.scanlines * 256 / 100 * 7 / 10);
        for (int y = 0; y < 240; y++) {
            const uint32_t *src = frame + y * 256;
            uint32_t *a = lined + y * 512, *b = a + 256;
            memcpy(a, src, 256 * 4);
            for (int x = 0; x < 256; x++) {
                uint32_t c = src[x];
                b[x] = 0xFF000000u | ((((c >> 16) & 0xFF) * keep >> 8) << 16) | ((((c >> 8) & 0xFF) * keep >> 8) << 8) | (((c & 0xFF) * keep) >> 8);
            }
        }
        ctx = cLined;
    }
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.view.layer.contents = (__bridge id)img;
    [CATransaction commit];
    CGImageRelease(img);
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    gSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    /* earlier builds had another app identifier: bring their settings along once */
    NSUserDefaults *ud = [NSUserDefaults standardUserDefaults];
    if (![ud objectForKey:@"CastlevaniaSettings2"] && ![ud objectForKey:@"CastlevaniaSettings"]) {
        NSUserDefaults *old = [[NSUserDefaults alloc] initWithSuiteName:@"local.castlevania.port"];
        for (NSString *k in @[@"CastlevaniaSettings2", @"CastlevaniaSettings", @"CastlevaniaSlot"]) {
            id v = [old objectForKey:k];
            if (v) [ud setObject:v forKey:k];
        }
    }
    settings_load();
    gamepads_start();
    gCfg.sprite_limit = gSettings.original_flicker;
    gCfg.extra_cycles = gSettings.original_slowdown ? 0 : 60000;
    nes_show_boss_bar = gSettings.show_boss_bar;
    nes_no_timer = gSettings.no_timer;
    gVolume = gSettings.volume / 100.0f;
    NSString *romPath = [[NSBundle mainBundle] pathForResource:@"cv" ofType:@"nes"];
    NSData *rom = romPath ? [NSData dataWithContentsOfFile:romPath] : nil;
    const char *err = rom ? nes_load(rom.bytes, rom.length, &gCfg) : "ROM missing from the app bundle";
    if (err) {
        NSAlert *a = [NSAlert new];
        a.messageText = @"Multivania could not start";
        a.informativeText = [NSString stringWithUTF8String:err];
        [a runModal];
        [NSApp terminate:nil];
        return;
    }
    apply_picture_and_colours();
    NSString *dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Multivania"];
    /* earlier builds were called "Castlevania Port": bring their save states along */
    NSString *oldDir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Castlevania Port"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:dir] && [[NSFileManager defaultManager] fileExistsAtPath:oldDir])
        [[NSFileManager defaultManager] moveItemAtPath:oldDir toPath:dir error:nil];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    gStateDir = [dir stringByAppendingPathComponent:@"States"];
    [[NSFileManager defaultManager] createDirectoryAtPath:gStateDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *old = [dir stringByAppendingPathComponent:@"quicksave.state"];   /* the single quick save of earlier versions */
    if ([[NSFileManager defaultManager] fileExistsAtPath:old] && ![[NSFileManager defaultManager] fileExistsAtPath:[self slotPath:1 ext:@"state"]])
        [[NSFileManager defaultManager] moveItemAtPath:old toPath:[self slotPath:1 ext:@"state"] error:nil];
    gSlot = (int)[[NSUserDefaults standardUserDefaults] integerForKey:@"CastlevaniaSlot"];
    if (gSlot < 1 || gSlot > NSLOTS_STATE) gSlot = 1;

    NSRect r = NSMakeRect(0, 0, 256 * 3 * 8 / 7, 240 * 3);   // 8:7 pixel aspect, like a TV
    self.window = [[NSWindow alloc] initWithContentRect:r
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"Multivania";
    self.window.delegate = self;
    self.window.contentAspectRatio = r.size;
    self.window.backgroundColor = NSColor.blackColor;
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    self.view = [[GameView alloc] initWithFrame:r];
    self.view.wantsLayer = YES;
    self.view.layer.backgroundColor = NSColor.blackColor.CGColor;
    self.view.layer.magnificationFilter = gSettings.smooth ? kCAFilterLinear : kCAFilterNearest;
    self.view.layer.contentsGravity = kCAGravityResize;   /* the window itself keeps the chosen pixel shape */
    self.view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
    self.window.contentView = self.view;
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.view];
    [self buildMenu];
    [self applyWindowSize];

    audio_start();
    CVDisplayLinkCreateWithActiveCGDisplays(&gLink);
    CVTime p = CVDisplayLinkGetNominalOutputVideoRefreshPeriod(gLink);
    if (p.timeValue > 0) gRefresh = (double)p.timeScale / (double)p.timeValue;
    CVDisplayLinkSetOutputCallback(gLink, link_cb, (__bridge void *)self);
    CVDisplayLinkStart(gLink);
}

- (void)windowDidChangeScreen:(NSNotification *)n {
    NSNumber *num = self.window.screen.deviceDescription[@"NSScreenNumber"];
    CGDirectDisplayID did = num ? num.unsignedIntValue : CGMainDisplayID();
    CVDisplayLinkSetCurrentCGDisplay(gLink, did);
    CVTime p = CVDisplayLinkGetNominalOutputVideoRefreshPeriod(gLink);
    if (p.timeValue > 0) gRefresh = (double)p.timeScale / (double)p.timeValue;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)s { return YES; }

- (NSMenuItem *)item:(NSString *)t action:(SEL)a key:(NSString *)k {
    NSMenuItem *i = [[NSMenuItem alloc] initWithTitle:t action:a keyEquivalent:k];
    i.target = self;
    return i;
}

- (void)buildMenu {
    NSMenu *bar = [NSMenu new];
    NSMenuItem *appItem = [NSMenuItem new];
    [bar addItem:appItem];
    NSMenu *appMenu = [NSMenu new];
    [appMenu addItem:[self item:@"Settings…" action:@selector(showPrefs:) key:@","]];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Quit Multivania" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;

    NSMenuItem *gameItem = [NSMenuItem new];
    [bar addItem:gameItem];
    NSMenu *game = [[NSMenu alloc] initWithTitle:@"Game"];
    [game addItem:[self item:@"Settings…  (Esc)" action:@selector(showPrefs:) key:@""]];
    [game addItem:[NSMenuItem separatorItem]];
    [game addItem:[self item:@"Pause" action:@selector(togglePause:) key:@"p"]];
    [game addItem:[self item:@"Reset" action:@selector(reset:) key:@"r"]];
    [game addItem:[NSMenuItem separatorItem]];
    NSMenuItem *flick = [self item:@"Original Sprite Flicker" action:@selector(toggleFlicker:) key:@"1"];
    NSMenuItem *slow = [self item:@"Original Slowdown" action:@selector(toggleSlowdown:) key:@"2"];
    [game addItem:flick];
    [game addItem:slow];
    [game addItem:[self item:@"No Time Limit" action:@selector(toggleTimer:) key:@"3"]];
    gameItem.submenu = game;

    /* save states: nine slots, each with a picture of the moment and when it was saved */
    NSMenuItem *statesItem = [NSMenuItem new];
    [bar addItem:statesItem];
    NSMenu *states = [[NSMenu alloc] initWithTitle:@"States"];
    [states addItem:[self item:@"Quick Save (current slot)" action:@selector(saveState:) key:@"s"]];
    [states addItem:[self item:@"Quick Load (current slot)" action:@selector(loadState:) key:@"l"]];
    [states addItem:[NSMenuItem separatorItem]];
    NSMenuItem *saveTo = [[NSMenuItem alloc] initWithTitle:@"Save to Slot" action:nil keyEquivalent:@""];
    gSaveMenu = [[NSMenu alloc] initWithTitle:@"Save to Slot"]; gSaveMenu.delegate = self;
    saveTo.submenu = gSaveMenu;
    [states addItem:saveTo];
    NSMenuItem *loadFrom = [[NSMenuItem alloc] initWithTitle:@"Load from Slot" action:nil keyEquivalent:@""];
    gLoadMenu = [[NSMenu alloc] initWithTitle:@"Load from Slot"]; gLoadMenu.delegate = self;
    loadFrom.submenu = gLoadMenu;
    [states addItem:loadFrom];
    [self refreshSlotMenus];
    [states addItem:[NSMenuItem separatorItem]];
    [states addItem:[self item:@"Show Save Folder" action:@selector(showStateFolder:) key:@""]];
    statesItem.submenu = states;

    NSMenuItem *viewItem = [NSMenuItem new];
    [bar addItem:viewItem];
    NSMenu *view = [[NSMenu alloc] initWithTitle:@"View"];
    NSMenuItem *fs = [[NSMenuItem alloc] initWithTitle:@"Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
    fs.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [view addItem:fs];
    [view addItem:[self item:@"Show FPS" action:@selector(toggleFps:) key:@"F"]];
    [view addItem:[self item:@"Show Boss Health" action:@selector(toggleBossBar:) key:@"B"]];
    [view addItem:[NSMenuItem separatorItem]];
    NSMenuItem *pic = [[NSMenuItem alloc] initWithTitle:@"Picture" action:nil keyEquivalent:@""];
    NSMenu *picMenu = [[NSMenu alloc] initWithTitle:@"Picture"];
    for (int i = 0; i < kPicturePresetCount; i++) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:kPicturePresets[i].name]
                                                    action:@selector(choosePicturePreset:) keyEquivalent:@""];
        it.tag = i; it.target = self;
        [picMenu addItem:it];
    }
    pic.submenu = picMenu;
    [view addItem:pic];
    viewItem.submenu = view;
    NSApp.mainMenu = bar;
}

- (BOOL)validateMenuItem:(NSMenuItem *)m {
    if (m.action == @selector(toggleFlicker:)) m.state = gCfg.sprite_limit ? NSControlStateValueOn : NSControlStateValueOff;
    if (m.action == @selector(toggleSlowdown:)) m.state = gCfg.extra_cycles ? NSControlStateValueOff : NSControlStateValueOn;
    if (m.action == @selector(choosePicturePreset:)) m.state = picture_preset_current() == m.tag ? NSControlStateValueOn : NSControlStateValueOff;
    if (m.action == @selector(toggleTimer:)) m.state = gSettings.no_timer ? NSControlStateValueOn : NSControlStateValueOff;
    if (m.action == @selector(toggleBossBar:)) m.state = gSettings.show_boss_bar ? NSControlStateValueOn : NSControlStateValueOff;
    if (m.action == @selector(toggleFps:)) m.state = gSettings.show_fps ? NSControlStateValueOn : NSControlStateValueOff;
    if (m.action == @selector(togglePause:)) m.state = gPaused ? NSControlStateValueOn : NSControlStateValueOff;
    return YES;
}
- (void)togglePause:(id)s { gPaused = !gPaused; }
- (void)reset:(id)s { nes_reset(); }
- (void)toggleFlicker:(id)s { gSettings.original_flicker = !gSettings.original_flicker; settings_save(); app_settings_changed(); }
- (void)toggleSlowdown:(id)s { gSettings.original_slowdown = !gSettings.original_slowdown; settings_save(); app_settings_changed(); }
- (void)showPrefs:(id)s { prefs_show(); }
- (void)choosePicturePreset:(NSMenuItem *)m { picture_preset_apply((int)m.tag); settings_save(); app_settings_changed(); }
- (void)toggleTimer:(id)s { gSettings.no_timer = !gSettings.no_timer; settings_save(); app_settings_changed(); }
- (void)toggleBossBar:(id)s { gSettings.show_boss_bar = !gSettings.show_boss_bar; settings_save(); app_settings_changed(); }
- (void)toggleFps:(id)s { gSettings.show_fps = !gSettings.show_fps; settings_save(); app_settings_changed(); }

- (NSSize)baseSize { return NSMakeSize(gSettings.square_pixels ? 256 : 256 * 8.0 / 7.0, 240); }

- (void)applyWindowSize {
    NSSize b = [self baseSize];
    self.window.contentAspectRatio = b;
    if (self.window.styleMask & NSWindowStyleMaskFullScreen) return;
    NSRect f = self.window.frame;
    NSRect c = [self.window contentRectForFrameRect:f];
    NSSize want = NSMakeSize(round(b.width * gSettings.scale), b.height * gSettings.scale);
    NSRect nc = NSMakeRect(NSMidX(c) - want.width / 2, NSMidY(c) - want.height / 2, want.width, want.height);
    [self.window setFrame:[self.window frameRectForContentRect:nc] display:YES animate:NO];
}

static void apply_picture_and_colours(void) {
    nes_set_picture(gSettings.picture_palette, gSettings.saturation, gSettings.brightness, gSettings.contrast, gSettings.gamma);
    for (int p = 0; p < NPLAYERS; p++) nes_player_colour[p] = gSettings.player_colour[p];
    nes_outline_players = gSettings.outline_players;
    nes_max_players = gSettings.max_players;
}

- (void)settingsChanged {
    apply_picture_and_colours();
    self.view.layer.magnificationFilter = gSettings.smooth ? kCAFilterLinear : kCAFilterNearest;
    gCfg.sprite_limit = gSettings.original_flicker;
    gCfg.extra_cycles = gSettings.original_slowdown ? 0 : 60000;
    nes_set_config(&gCfg);
    nes_show_boss_bar = gSettings.show_boss_bar;
    nes_no_timer = gSettings.no_timer;
    gVolume = gSettings.volume / 100.0f;
    [self applyWindowSize];
}
- (NSString *)slotPath:(int)slot ext:(NSString *)ext {
    return [gStateDir stringByAppendingPathComponent:[NSString stringWithFormat:@"slot%d.%@", slot, ext]];
}
- (void)saveSlot:(int)slot {
    NSMutableData *d = [NSMutableData dataWithLength:nes_state_size()];
    nes_state_save(d.mutableBytes);
    if (![d writeToFile:[self slotPath:slot ext:@"state"] atomically:YES]) { NSBeep(); return; }
    /* a small picture of the moment, for the menu */
    CGContextRef ctx = CGBitmapContextCreate((void *)nes_framebuffer, 256, 240, 8, 256 * 4, gSpace,
                                             kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[self slotPath:slot ext:@"png"] atomically:YES];
    CGImageRelease(img); CGContextRelease(ctx);
    NSDictionary *info = @{@"stage": @(nes_peek(0x28) + 1)};
    [info writeToFile:[self slotPath:slot ext:@"plist"] atomically:YES];
    gSlot = slot;
    [[NSUserDefaults standardUserDefaults] setInteger:gSlot forKey:@"CastlevaniaSlot"];
    [self refreshSlotMenus];
}
- (void)loadSlot:(int)slot {
    NSData *d = [NSData dataWithContentsOfFile:[self slotPath:slot ext:@"state"]];
    if (d.length != nes_state_size()) { NSBeep(); return; }     /* empty, or saved by a different version */
    nes_state_load(d.bytes);
    gSlot = slot;
    [[NSUserDefaults standardUserDefaults] setInteger:gSlot forKey:@"CastlevaniaSlot"];
    [self refreshSlotMenus];
}
- (void)saveState:(id)s { [self saveSlot:gSlot]; }
- (void)loadState:(id)s { [self loadSlot:gSlot]; }
- (void)saveToSlot:(NSMenuItem *)m { [self saveSlot:(int)m.tag]; }
- (void)loadFromSlot:(NSMenuItem *)m { [self loadSlot:(int)m.tag]; }
- (void)showStateFolder:(id)s { [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:gStateDir]]; }

/* "Slot 3 — Stage 05, Dec 6 at 2:14 PM", with a picture of the moment.
   Rebuilt when the menu opens and after a save or load, never per key press: AppKit asks a
   delegate's menuNeedsUpdate: on every key event while it looks for key equivalents, and
   rebuilding (file reads, picture decoding) on each key-repeat stalled the game while a
   key was held. */
- (void)menuWillOpen:(NSMenu *)menu { [self refreshSlotMenu:menu]; }
- (void)refreshSlotMenus { [self refreshSlotMenu:gSaveMenu]; [self refreshSlotMenu:gLoadMenu]; }
- (void)refreshSlotMenu:(NSMenu *)menu {
    if (menu != gSaveMenu && menu != gLoadMenu) return;
    BOOL saving = menu == gSaveMenu;
    [menu removeAllItems];
    NSDateFormatter *f = [NSDateFormatter new];
    f.dateStyle = NSDateFormatterMediumStyle; f.timeStyle = NSDateFormatterShortStyle;
    f.doesRelativeDateFormatting = YES;
    for (int slot = 1; slot <= NSLOTS_STATE; slot++) {
        NSString *path = [self slotPath:slot ext:@"state"];
        NSDictionary *attrs = [[NSFileManager defaultManager] attributesOfItemAtPath:path error:nil];
        NSString *title;
        if (attrs) {
            NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[self slotPath:slot ext:@"plist"]];
            NSString *stage = info[@"stage"] ? [NSString stringWithFormat:@"Stage %02d, ", [info[@"stage"] intValue]] : @"";
            title = [NSString stringWithFormat:@"Slot %d — %@%@", slot, stage, [f stringFromDate:attrs.fileModificationDate]];
        } else title = [NSString stringWithFormat:@"Slot %d — empty", slot];
        if (slot == gSlot) title = [title stringByAppendingString:@"  (current)"];
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:saving ? @selector(saveToSlot:) : @selector(loadFromSlot:)
                                             keyEquivalent:[NSString stringWithFormat:@"%d", slot]];
        it.keyEquivalentModifierMask = NSEventModifierFlagCommand | (saving ? NSEventModifierFlagControl : NSEventModifierFlagOption);
        it.tag = slot; it.target = self;
        if (!saving && !attrs) it.action = nil;                          /* nothing to load */
        NSImage *pic = attrs ? [[NSImage alloc] initWithContentsOfFile:[self slotPath:slot ext:@"png"]] : nil;
        if (pic) { pic.size = NSMakeSize(64, 60); it.image = pic; }
        [menu addItem:it];
    }
}
@end

void app_settings_changed(void) { [(AppDelegate *)NSApp.delegate settingsChanged]; }

/* save states, for the Save States tab in Settings */
NSString *app_state_path(int slot, NSString *ext) { return [(AppDelegate *)NSApp.delegate slotPath:slot ext:ext]; }
void app_state_save(int slot) { [(AppDelegate *)NSApp.delegate saveSlot:slot]; }
BOOL app_state_load(int slot) {
    if (![[NSFileManager defaultManager] fileExistsAtPath:app_state_path(slot, @"state")]) return NO;
    [(AppDelegate *)NSApp.delegate loadSlot:slot];
    return YES;
}
void app_state_delete(int slot) {
    for (NSString *ext in @[@"state", @"png", @"plist"]) [[NSFileManager defaultManager] removeItemAtPath:app_state_path(slot, ext) error:nil];
    [(AppDelegate *)NSApp.delegate refreshSlotMenus];
}
int app_state_current_slot(void) { return gSlot; }
void app_state_show_folder(void) { [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:gStateDir]]; }

int main(int argc, const char **argv) {
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        AppDelegate *d = [AppDelegate new];
        app.delegate = d;
        [app activateIgnoringOtherApps:YES];
        [app run];
    }
    return 0;
}
