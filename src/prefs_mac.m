/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
// Preferences window: per-player controls (keyboard + controller, two bindings each,
// press-to-assign), controller assignment, video, sound and gameplay options.
#import "settings_mac.h"
#define MAXPADS 12

@interface PrefsController : NSObject <NSWindowDelegate>
+ (instancetype)shared;
- (void)show;
- (BOOL)isVisible;
@end

BOOL prefs_window_visible(void) { return [[PrefsController shared] isVisible]; }
void prefs_show(void) { [[PrefsController shared] show]; }

@implementation PrefsController {
    NSWindow *_win;
    NSPopUpButton *_playerPopup, *_controllerPopup, *_scalePopup, *_aspectPopup;
    NSSlider *_scanSlider, *_volSlider, *_satSlider, *_brightSlider, *_contrastSlider, *_gammaSlider;
    NSPopUpButton *_presetPopup, *_palettePopup, *_colourPopups[NPLAYERS];
    NSView *_swatches[NPLAYERS];
    NSButton *_smoothBox, *_outlineBox;
    NSButton *_flickerBox, *_slowBox, *_fpsBox, *_bossBox, *_timerBox;
    NSPopUpButton *_maxPlayersPopup;
    NSImageView *_statePics[NSTATE_SLOTS];
    NSTextField *_stateLabels[NSTATE_SLOTS];
    NSButton *_stateLoad[NSTATE_SLOTS], *_stateDelete[NSTATE_SLOTS];
    NSBox *_stateCards[NSTATE_SLOTS];
    NSMutableArray<NSButton *> *_slots;      /* ACT_COUNT rows x 4 columns: key1 key2 pad1 pad2 */
    NSTextField *_hint;
    int _player;
    int _capRow, _capCol;                    /* slot being assigned, -1 = none */
    BOOL _padBaseline[MAXPADS][PE_COUNT];
    NSTextField *_detected;
    id _keyMonitor;
    NSTimer *_padTimer;
}

+ (instancetype)shared {
    static PrefsController *p;
    if (!p) p = [PrefsController new];
    return p;
}

- (BOOL)isVisible { return _win && _win.isVisible; }

// ---------------------------------------------------------------- building the window
static NSTextField *label(NSString *s, NSRect r, BOOL bold) {
    NSTextField *t = [NSTextField labelWithString:s];
    t.frame = r;
    if (bold) t.font = [NSFont boldSystemFontOfSize:NSFont.systemFontSize];
    return t;
}

- (NSView *)controlsTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    [v addSubview:label(@"Player:", NSMakeRect(20, 392, 60, 20), NO)];
    _playerPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(80, 386, 130, 28) pullsDown:NO];
    for (int p = 0; p < NPLAYERS; p++) [_playerPopup addItemWithTitle:[NSString stringWithFormat:@"Player %d", p + 1]];
    _playerPopup.target = self; _playerPopup.action = @selector(playerChanged:);
    [v addSubview:_playerPopup];

    [v addSubview:label(@"Controller:", NSMakeRect(240, 392, 80, 20), NO)];
    _controllerPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(320, 386, 300, 28) pullsDown:NO];
    _controllerPopup.target = self; _controllerPopup.action = @selector(controllerChanged:);
    [v addSubview:_controllerPopup];
    _detected = label(@"", NSMakeRect(240, 368, 390, 15), NO);
    _detected.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _detected.textColor = NSColor.secondaryLabelColor;
    _detected.lineBreakMode = NSLineBreakByTruncatingTail;
    [v addSubview:_detected];

    [v addSubview:label(@"Action", NSMakeRect(20, 349, 110, 18), YES)];
    [v addSubview:label(@"Keyboard", NSMakeRect(140, 349, 200, 18), YES)];
    [v addSubview:label(@"Controller", NSMakeRect(390, 349, 200, 18), YES)];

    _slots = [NSMutableArray array];
    for (int a = 0; a < ACT_COUNT; a++) {
        CGFloat y = 318 - a * 34;
        [v addSubview:label(kActionNames[a], NSMakeRect(20, y + 4, 115, 18), NO)];
        for (int col = 0; col < 4; col++) {
            CGFloat x = col < 2 ? 135 + col * 120 : 385 + (col - 2) * 120;
            NSButton *b = [NSButton buttonWithTitle:@"" target:self action:@selector(slotClicked:)];
            b.frame = NSMakeRect(x, y, 116, 28);
            b.tag = a * 4 + col;
            [v addSubview:b];
            [_slots addObject:b];
        }
    }
    _hint = label(@"Click a slot, then press a key or button. Esc cancels, Delete clears.",
                  NSMakeRect(20, 24, 455, 18), NO);
    _hint.textColor = NSColor.secondaryLabelColor;
    [v addSubview:_hint];
    NSButton *reset = [NSButton buttonWithTitle:@"Restore Defaults" target:self action:@selector(restoreDefaults:)];
    reset.frame = NSMakeRect(480, 18, 140, 30);
    [v addSubview:reset];
    return v;
}

- (NSView *)videoTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    [v addSubview:label(@"Window size:", NSMakeRect(40, 370, 140, 20), NO)];
    _scalePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(190, 364, 160, 28) pullsDown:NO];
    for (int s = 2; s <= 5; s++) { [_scalePopup addItemWithTitle:[NSString stringWithFormat:@"%d×", s]]; _scalePopup.lastItem.tag = s; }
    _scalePopup.target = self; _scalePopup.action = @selector(videoChanged:);
    [v addSubview:_scalePopup];

    [v addSubview:label(@"Pixel shape:", NSMakeRect(40, 325, 140, 20), NO)];
    _aspectPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(190, 319, 220, 28) pullsDown:NO];
    [_aspectPopup addItemWithTitle:@"8:7, like a TV"];
    [_aspectPopup addItemWithTitle:@"Square pixels"];
    _aspectPopup.target = self; _aspectPopup.action = @selector(videoChanged:);
    [v addSubview:_aspectPopup];

    [v addSubview:label(@"On screen:", NSMakeRect(40, 272, 140, 20), NO)];
    _bossBox = [NSButton checkboxWithTitle:@"Boss health bar (under the player 1 and 2 bars)" target:self action:@selector(videoChanged:)];
    _bossBox.frame = NSMakeRect(188, 270, 430, 22);
    [v addSubview:_bossBox];
    _fpsBox = [NSButton checkboxWithTitle:@"FPS counter (frames shown / game frames per second)" target:self action:@selector(videoChanged:)];
    _fpsBox.frame = NSMakeRect(188, 240, 430, 22);
    [v addSubview:_fpsBox];
    NSTextField *t = label(@"Colours, scanlines and smoothing are on the Picture tab.", NSMakeRect(40, 190, 560, 18), NO);
    t.textColor = NSColor.secondaryLabelColor;
    [v addSubview:t];
    return v;
}

/* one slider row on the Picture tab: label, slider, a note on each end */
- (NSSlider *)sliderRow:(NSString *)name y:(CGFloat)y min:(double)lo max:(double)hi left:(NSString *)l right:(NSString *)r in:(NSView *)v {
    [v addSubview:label(name, NSMakeRect(40, y + 2, 140, 20), NO)];
    NSSlider *s = [NSSlider sliderWithValue:lo minValue:lo maxValue:hi target:self action:@selector(pictureChanged:)];
    s.frame = NSMakeRect(190, y, 300, 24);
    [v addSubview:s];
    NSTextField *a = label(l, NSMakeRect(190, y - 16, 120, 14), NO), *b = label(r, NSMakeRect(390, y - 16, 100, 14), NO);
    a.font = b.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    a.textColor = b.textColor = NSColor.secondaryLabelColor;
    b.alignment = NSTextAlignmentRight;
    [v addSubview:a]; [v addSubview:b];
    return s;
}

- (NSView *)pictureTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    [v addSubview:label(@"Preset:", NSMakeRect(40, 382, 140, 20), YES)];
    _presetPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(190, 376, 220, 28) pullsDown:NO];
    for (int i = 0; i < kPicturePresetCount; i++) [_presetPopup addItemWithTitle:[NSString stringWithUTF8String:kPicturePresets[i].name]];
    [_presetPopup addItemWithTitle:@"Custom"];
    _presetPopup.target = self; _presetPopup.action = @selector(presetChanged:);
    [v addSubview:_presetPopup];

    [v addSubview:label(@"Colours:", NSMakeRect(40, 337, 140, 20), NO)];
    _palettePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(190, 331, 220, 28) pullsDown:NO];
    for (NSString *s in @[@"Standard", @"TV composite", @"Sepia", @"Black & white"]) [_palettePopup addItemWithTitle:s];
    _palettePopup.target = self; _palettePopup.action = @selector(pictureChanged:);
    [v addSubview:_palettePopup];

    _satSlider = [self sliderRow:@"Saturation:" y:288 min:0 max:200 left:@"gray" right:@"vivid" in:v];
    _brightSlider = [self sliderRow:@"Brightness:" y:240 min:-50 max:50 left:@"darker" right:@"brighter" in:v];
    _contrastSlider = [self sliderRow:@"Contrast:" y:192 min:50 max:150 left:@"flat" right:@"punchy" in:v];
    _gammaSlider = [self sliderRow:@"Midtones:" y:144 min:50 max:200 left:@"deeper" right:@"lighter" in:v];
    _scanSlider = [self sliderRow:@"Scanlines:" y:96 min:0 max:100 left:@"off" right:@"strong" in:v];
    _smoothBox = [NSButton checkboxWithTitle:@"Smooth pixels (soft scaling instead of sharp squares)" target:self action:@selector(pictureChanged:)];
    _smoothBox.frame = NSMakeRect(188, 48, 430, 22);
    [v addSubview:_smoothBox];
    NSButton *reset = [NSButton buttonWithTitle:@"Original Picture" target:self action:@selector(pictureReset:)];
    reset.frame = NSMakeRect(470, 12, 150, 30);
    [v addSubview:reset];
    return v;
}

- (NSView *)playersTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    [v addSubview:label(@"Players:", NSMakeRect(30, 392, 80, 20), YES)];
    _maxPlayersPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(110, 386, 230, 28) pullsDown:NO];
    [_maxPlayersPopup addItemWithTitle:@"Up to 4 (standard)"];      _maxPlayersPopup.lastItem.tag = 4;
    [_maxPlayersPopup addItemWithTitle:@"Up to 6 (experimental)"];  _maxPlayersPopup.lastItem.tag = 6;
    [_maxPlayersPopup addItemWithTitle:@"Up to 8 (experimental)"];  _maxPlayersPopup.lastItem.tag = 8;
    _maxPlayersPopup.target = self; _maxPlayersPopup.action = @selector(gameplayChanged:);
    [v addSubview:_maxPlayersPopup];
    NSTextField *j = label(@"In TWO PLAYERS mode, players 2 and up join by pressing Start during a stage.", NSMakeRect(30, 362, 580, 18), NO);
    j.textColor = NSColor.secondaryLabelColor;
    [v addSubview:j];
    NSTextField *t = label(@"Colours: each player's Simon, and their name and health bar in the HUD.", NSMakeRect(30, 326, 580, 20), YES);
    [v addSubview:t];
    for (int p = 0; p < NPLAYERS; p++) {
        CGFloat y = 286 - (p % 4) * 46, x0 = p < 4 ? 30 : 330;      /* players 5-8 (six/eight-player modes) on the right */
        [v addSubview:label([NSString stringWithFormat:@"Player %d:", p + 1], NSMakeRect(x0, y + 4, 80, 20), YES)];
        NSPopUpButton *b = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(x0 + 80, y, 150, 28) pullsDown:NO];
        for (int c = 0; c < nes_colour_count; c++) [b addItemWithTitle:[NSString stringWithUTF8String:nes_colour_names[c]]];
        b.tag = p; b.target = self; b.action = @selector(colourChanged:);
        [v addSubview:b];
        _colourPopups[p] = b;
        NSView *sw = [[NSView alloc] initWithFrame:NSMakeRect(x0 + 238, y + 3, 36, 22)];
        sw.wantsLayer = YES; sw.layer.cornerRadius = 4; sw.layer.borderWidth = 1;
        sw.layer.borderColor = NSColor.separatorColor.CGColor;
        [v addSubview:sw];
        _swatches[p] = sw;
    }
    _outlineBox = [NSButton checkboxWithTitle:@"Outline players where they blend into the background" target:self action:@selector(colourChanged:)];
    _outlineBox.frame = NSMakeRect(28, 86, 520, 22);
    _outlineBox.tag = -1;
    [v addSubview:_outlineBox];
    NSTextField *n = [NSTextField wrappingLabelWithString:@"Players 5-8 only play in the six- and eight-player modes. Those are experimental: players 3-6 (or 3-8) show in compact blocks along the bottom, and with eight players 1-4 move to compact blocks at the top. More players also means more of them holding the screen at its edges."];
    n.frame = NSMakeRect(30, 14, 590, 64);
    n.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    n.textColor = NSColor.secondaryLabelColor;
    [v addSubview:n];
    return v;
}

- (NSView *)gameplayTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    [v addSubview:label(@"Volume:", NSMakeRect(40, 392, 100, 20), YES)];
    _volSlider = [NSSlider sliderWithValue:100 minValue:0 maxValue:100 target:self action:@selector(videoChanged:)];
    _volSlider.frame = NSMakeRect(140, 390, 300, 24);
    [v addSubview:_volSlider];
    [v addSubview:label(@"Game:", NSMakeRect(40, 342, 100, 20), YES)];
    _flickerBox = [NSButton checkboxWithTitle:@"Original sprite flicker (8 sprites per line, like the NES)" target:self action:@selector(gameplayChanged:)];
    _flickerBox.frame = NSMakeRect(140, 340, 480, 24);
    [v addSubview:_flickerBox];
    _slowBox = [NSButton checkboxWithTitle:@"Original slowdown (no extra processing time)" target:self action:@selector(gameplayChanged:)];
    _slowBox.frame = NSMakeRect(140, 310, 480, 24);
    _timerBox = [NSButton checkboxWithTitle:@"No time limit (the stage timer stops and is hidden)" target:self action:@selector(gameplayChanged:)];
    _timerBox.frame = NSMakeRect(140, 280, 480, 24);
    [v addSubview:_timerBox];
    [v addSubview:_slowBox];
    return v;
}

/* Save States: nine slots, each a card with a picture, when it was saved, and buttons */
- (NSView *)statesTab {
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 640, 430)];
    for (int i = 0; i < NSTATE_SLOTS; i++) {
        int col = i % 3, row = i / 3;
        NSRect fr = NSMakeRect(8 + col * 208, 296 - row * 128, 200, 124);
        NSBox *card = [[NSBox alloc] initWithFrame:fr];
        card.boxType = NSBoxCustom; card.cornerRadius = 6; card.borderWidth = 1;
        card.borderColor = NSColor.separatorColor; card.fillColor = NSColor.controlBackgroundColor;
        card.titlePosition = NSNoTitle;
        [v addSubview:card];
        _stateCards[i] = card;
        NSImageView *pic = [[NSImageView alloc] initWithFrame:NSMakeRect(fr.origin.x + 6, fr.origin.y + 33, 92, 86)];
        pic.imageScaling = NSImageScaleProportionallyUpOrDown;
        pic.wantsLayer = YES; pic.layer.backgroundColor = NSColor.blackColor.CGColor; pic.layer.magnificationFilter = kCAFilterNearest;
        [v addSubview:pic];
        _statePics[i] = pic;
        NSTextField *l = [NSTextField wrappingLabelWithString:@""];
        l.frame = NSMakeRect(fr.origin.x + 104, fr.origin.y + 36, 92, 82);
        l.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
        [v addSubview:l];
        _stateLabels[i] = l;
        NSButton *save = [NSButton buttonWithTitle:@"Save" target:self action:@selector(stateSave:)];
        save.frame = NSMakeRect(fr.origin.x + 4, fr.origin.y + 4, 64, 26); save.tag = i + 1;
        save.controlSize = NSControlSizeSmall;
        [v addSubview:save];
        NSButton *load = [NSButton buttonWithTitle:@"Load" target:self action:@selector(stateLoad:)];
        load.frame = NSMakeRect(fr.origin.x + 68, fr.origin.y + 4, 64, 26); load.tag = i + 1;
        load.controlSize = NSControlSizeSmall;
        [v addSubview:load];
        _stateLoad[i] = load;
        NSButton *del = [NSButton buttonWithTitle:@"Delete" target:self action:@selector(stateDelete:)];
        del.frame = NSMakeRect(fr.origin.x + 132, fr.origin.y + 4, 64, 26); del.tag = i + 1;
        del.controlSize = NSControlSizeSmall;
        [v addSubview:del];
        _stateDelete[i] = del;
    }
    NSTextField *n = label(@"Save stores the game as it is right now. Load closes Settings and carries on from there.", NSMakeRect(10, 10, 470, 18), NO);
    n.textColor = NSColor.secondaryLabelColor;
    n.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    [v addSubview:n];
    NSButton *folder = [NSButton buttonWithTitle:@"Show Folder" target:self action:@selector(stateFolder:)];
    folder.frame = NSMakeRect(500, 4, 120, 30);
    [v addSubview:folder];
    return v;
}

- (void)refreshStates {
    if (!_statePics[0]) return;
    NSDateFormatter *f = [NSDateFormatter new];
    f.dateStyle = NSDateFormatterMediumStyle; f.timeStyle = NSDateFormatterShortStyle;
    f.doesRelativeDateFormatting = YES;
    int cur = app_state_current_slot();
    for (int i = 0; i < NSTATE_SLOTS; i++) {
        int slot = i + 1;
        NSDictionary *attrs = [[NSFileManager defaultManager] attributesOfItemAtPath:app_state_path(slot, @"state") error:nil];
        NSMutableString *s = [NSMutableString stringWithFormat:@"Slot %d%@\n", slot, slot == cur ? @"  (current)" : @""];
        if (attrs) {
            NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:app_state_path(slot, @"plist")];
            if (info[@"stage"]) [s appendFormat:@"Stage %02d\n", [info[@"stage"] intValue]];
            [s appendString:[f stringFromDate:attrs.fileModificationDate]];
        } else [s appendString:@"Empty"];
        _stateLabels[i].stringValue = s;
        _statePics[i].image = attrs ? [[NSImage alloc] initWithContentsOfFile:app_state_path(slot, @"png")] : nil;
        _stateLoad[i].enabled = attrs != nil;
        _stateDelete[i].enabled = attrs != nil;
        _stateCards[i].borderColor = slot == cur ? NSColor.controlAccentColor : NSColor.separatorColor;
    }
}
- (void)stateSave:(NSButton *)b { app_state_save((int)b.tag); [self refreshStates]; }
- (void)stateLoad:(NSButton *)b { if (app_state_load((int)b.tag)) [_win close]; else NSBeep(); }
- (void)stateFolder:(id)s { app_state_show_folder(); }
- (void)stateDelete:(NSButton *)b {
    int slot = (int)b.tag;
    NSAlert *a = [NSAlert new];
    a.messageText = [NSString stringWithFormat:@"Delete the save in slot %d?", slot];
    a.informativeText = @"This can't be undone.";
    [a addButtonWithTitle:@"Delete"];
    [a addButtonWithTitle:@"Cancel"];
    [a beginSheetModalForWindow:_win completionHandler:^(NSModalResponse r) {
        if (r == NSAlertFirstButtonReturn) { app_state_delete(slot); [self refreshStates]; }
    }];
}

- (void)build {
    _win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 660, 500)
                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                         backing:NSBackingStoreBuffered defer:NO];
    _win.title = @"Settings";
    _win.delegate = self;
    _win.releasedWhenClosed = NO;
    /* shows over the game even when the game is in full screen, on whichever Space is active */
    _win.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;
    _win.level = NSFloatingWindowLevel;
    NSTabView *tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(10, 10, 640, 480)];
    NSTabViewItem *c = [[NSTabViewItem alloc] initWithIdentifier:@"controls"]; c.label = @"Controls"; c.view = [self controlsTab];
    NSTabViewItem *vi = [[NSTabViewItem alloc] initWithIdentifier:@"display"]; vi.label = @"Display"; vi.view = [self videoTab];
    NSTabViewItem *g = [[NSTabViewItem alloc] initWithIdentifier:@"gameplay"]; g.label = @"Sound & Game"; g.view = [self gameplayTab];
    NSTabViewItem *pi = [[NSTabViewItem alloc] initWithIdentifier:@"picture"]; pi.label = @"Picture"; pi.view = [self pictureTab];
    NSTabViewItem *pl = [[NSTabViewItem alloc] initWithIdentifier:@"players"]; pl.label = @"Players"; pl.view = [self playersTab];
    NSTabViewItem *st = [[NSTabViewItem alloc] initWithIdentifier:@"states"]; st.label = @"Save States"; st.view = [self statesTab];
    [tabs addTabViewItem:c]; [tabs addTabViewItem:pl]; [tabs addTabViewItem:vi]; [tabs addTabViewItem:pi];
    [tabs addTabViewItem:g]; [tabs addTabViewItem:st];
    _win.contentView = tabs;
    _capRow = _capCol = -1;

    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(controllersChanged:) name:GamepadsChangedNotification object:nil];
}

- (void)show {
    if (!_win) [self build];
    [self refresh];
    if (!_win.isVisible) [_win center];
    [NSApp activateIgnoringOtherApps:YES];
    [_win makeKeyAndOrderFront:nil];
    [_win orderFrontRegardless];
    if (!_keyMonitor) {
        __weak PrefsController *weakSelf = self;
        _keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskFlagsChanged
                                                            handler:^NSEvent *(NSEvent *e) { return [weakSelf handleKey:e]; }];
    }
    if (!_padTimer)
        _padTimer = [NSTimer scheduledTimerWithTimeInterval:1.0 / 60 target:self selector:@selector(pollPads:) userInfo:nil repeats:YES];
}

- (void)windowWillClose:(NSNotification *)n {
    [self cancelCapture];
    if (_keyMonitor) { [NSEvent removeMonitor:_keyMonitor]; _keyMonitor = nil; }
    [_padTimer invalidate]; _padTimer = nil;
}

// ---------------------------------------------------------------- showing current values
- (void)refreshControllerPopup {
    [_controllerPopup removeAllItems];
    int n = gamepad_count();
    [_controllerPopup addItemWithTitle:@"None (keyboard only)"]; _controllerPopup.lastItem.tag = PAD_NONE;
    NSString *autoName = _player < n
        ? [NSString stringWithFormat:@"Automatic (now: %@)", gamepad_name(_player)]
        : [NSString stringWithFormat:@"Automatic (controller %d when connected)", _player + 1];
    [_controllerPopup addItemWithTitle:autoName]; _controllerPopup.lastItem.tag = PAD_AUTO;
    int shown = n > NPLAYERS ? n : NPLAYERS;
    for (int i = 0; i < shown; i++) {
        NSString *t = i < n ? [NSString stringWithFormat:@"Controller %d: %@", i + 1, gamepad_name(i)]
                            : [NSString stringWithFormat:@"Controller %d (not connected)", i + 1];
        [_controllerPopup addItemWithTitle:t]; _controllerPopup.lastItem.tag = i;
    }
    [_controllerPopup selectItemWithTag:gSettings.controller_for[_player]];
    if (n == 0) _detected.stringValue = @"No controller detected yet — plug one in or switch it on.";
    else {
        NSMutableArray *names = [NSMutableArray array];
        for (int i = 0; i < n; i++) [names addObject:[NSString stringWithFormat:@"%d: %@", i + 1, gamepad_name(i)]];
        _detected.stringValue = [NSString stringWithFormat:@"Detected: %@", [names componentsJoinedByString:@",  "]];
    }
}

/* the controller whose buttons the slots describe */
- (int)labelPad {
    int i = gamepad_index_for_player(_player);
    return i >= 0 ? i : (gamepad_count() ? 0 : -1);
}

- (void)refresh {
    [_playerPopup selectItemAtIndex:_player];
    [self refreshControllerPopup];
    int lp = [self labelPad];
    BOOL generic = lp >= 0 && gamepad_is_generic(lp);
    for (int a = 0; a < ACT_COUNT; a++)
        for (int col = 0; col < 4; col++) {
            NSButton *b = _slots[(NSUInteger)(a * 4 + col)];
            if (a == _capRow && col == _capCol) { b.title = col < 2 ? @"Press a key…" : @"Press a button…"; continue; }
            b.title = col < 2 ? key_name(gSettings.key[_player][a][col]) : gamepad_element_label(gSettings.pad[_player][a][col - 2], generic);
        }
    [_scalePopup selectItemWithTag:gSettings.scale];
    [_aspectPopup selectItemAtIndex:gSettings.square_pixels ? 1 : 0];
    _scanSlider.intValue = gSettings.scanlines;
    _satSlider.intValue = gSettings.saturation;
    _brightSlider.intValue = gSettings.brightness;
    _contrastSlider.intValue = gSettings.contrast;
    _gammaSlider.intValue = gSettings.gamma;
    _smoothBox.state = gSettings.smooth ? NSControlStateValueOn : NSControlStateValueOff;
    [_palettePopup selectItemAtIndex:gSettings.picture_palette];
    int pr = picture_preset_current();
    [_presetPopup selectItemAtIndex:pr >= 0 ? pr : kPicturePresetCount];
    _outlineBox.state = gSettings.outline_players ? NSControlStateValueOn : NSControlStateValueOff;
    for (int p = 0; p < NPLAYERS; p++) {
        [_colourPopups[p] selectItemAtIndex:gSettings.player_colour[p]];
        uint32_t rgb = nes_colour_rgb(gSettings.player_colour[p]);
        _swatches[p].layer.backgroundColor = [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255.0 green:((rgb >> 8) & 255) / 255.0
                                                                  blue:(rgb & 255) / 255.0 alpha:1].CGColor;
    }
    _fpsBox.state = gSettings.show_fps ? NSControlStateValueOn : NSControlStateValueOff;
    _bossBox.state = gSettings.show_boss_bar ? NSControlStateValueOn : NSControlStateValueOff;
    _volSlider.intValue = gSettings.volume;
    _flickerBox.state = gSettings.original_flicker ? NSControlStateValueOn : NSControlStateValueOff;
    _slowBox.state = gSettings.original_slowdown ? NSControlStateValueOn : NSControlStateValueOff;
    _timerBox.state = gSettings.no_timer ? NSControlStateValueOn : NSControlStateValueOff;
    [_maxPlayersPopup selectItemWithTag:gSettings.max_players];
    [self refreshStates];
}

- (void)changed {
    settings_save();
    app_settings_changed();
    [self refresh];
}

// ---------------------------------------------------------------- actions
- (void)playerChanged:(id)s {
    /* read the choice before anything redraws the window and resets the menu */
    int chosen = (int)_playerPopup.indexOfSelectedItem;
    if (chosen < 0 || chosen >= NPLAYERS) chosen = 0;
    _player = chosen;
    _capRow = _capCol = -1;
    [self refresh];
}
- (void)controllerChanged:(id)s { gSettings.controller_for[_player] = (int)_controllerPopup.selectedTag; [self changed]; }
- (void)controllersChanged:(NSNotification *)n { if (_win) [self refreshControllerPopup]; }
- (void)restoreDefaults:(id)s { [self cancelCapture]; settings_defaults_for_player(&gSettings, _player); [self changed]; }

- (void)videoChanged:(id)s {
    gSettings.scale = (int)_scalePopup.selectedTag;
    gSettings.square_pixels = _aspectPopup.indexOfSelectedItem == 1;
    gSettings.show_fps = _fpsBox.state == NSControlStateValueOn;
    gSettings.show_boss_bar = _bossBox.state == NSControlStateValueOn;
    gSettings.volume = _volSlider.intValue;
    [self changed];
}

- (void)pictureChanged:(id)s {
    gSettings.picture_palette = (int)_palettePopup.indexOfSelectedItem;
    gSettings.saturation = _satSlider.intValue;
    gSettings.brightness = _brightSlider.intValue;
    gSettings.contrast = _contrastSlider.intValue;
    gSettings.gamma = _gammaSlider.intValue;
    gSettings.scanlines = _scanSlider.intValue;
    gSettings.smooth = _smoothBox.state == NSControlStateValueOn;
    [self changed];
}
- (void)presetChanged:(id)s {
    int i = (int)_presetPopup.indexOfSelectedItem;
    if (i < kPicturePresetCount) picture_preset_apply(i);
    [self changed];
}
- (void)pictureReset:(id)s { picture_preset_apply(0); [self changed]; }
- (void)colourChanged:(NSControl *)b {
    int p = (int)b.tag;
    if (p >= 0 && p < NPLAYERS) gSettings.player_colour[p] = (int)((NSPopUpButton *)b).indexOfSelectedItem;
    else gSettings.outline_players = _outlineBox.state == NSControlStateValueOn;
    [self changed];
}

- (void)gameplayChanged:(id)s {
    gSettings.original_flicker = _flickerBox.state == NSControlStateValueOn;
    gSettings.original_slowdown = _slowBox.state == NSControlStateValueOn;
    gSettings.no_timer = _timerBox.state == NSControlStateValueOn;
    gSettings.max_players = (int)_maxPlayersPopup.selectedTag;
    [self changed];
}

// ---------------------------------------------------------------- press-to-assign
- (void)slotClicked:(NSButton *)b {
    _capRow = (int)b.tag / 4; _capCol = (int)b.tag % 4;
    /* buttons already held when assignment starts don't count */
    for (int i = 0; i < MAXPADS; i++)
        for (int e = 0; e < PE_COUNT; e++) _padBaseline[i][e] = gamepad_pressed(i, e);
    [self refresh];
}

- (void)cancelCapture { _capRow = _capCol = -1; if (_win) [self refresh]; }

- (void)assign:(int)value {
    if (_capRow < 0) return;
    if (_capCol < 2) gSettings.key[_player][_capRow][_capCol] = value;
    else gSettings.pad[_player][_capRow][_capCol - 2] = value;
    _capRow = _capCol = -1;
    [self changed];
}

- (NSEvent *)handleKey:(NSEvent *)e {
    /* Esc with nothing being assigned closes Settings (Esc in the game opens it) */
    if (_win.isKeyWindow && _capRow < 0 && e.type == NSEventTypeKeyDown && e.keyCode == 53 && !e.isARepeat) { [_win close]; return nil; }
    if (!_win.isKeyWindow || _capRow < 0) return e;
    if (e.type == NSEventTypeKeyDown) {
        if (e.keyCode == 53) { [self cancelCapture]; return nil; }                         /* Esc */
        if (e.keyCode == 51 || e.keyCode == 117) { [self assign:_capCol < 2 ? KEY_NONE : PE_NONE]; return nil; }   /* Delete */
        if (_capCol < 2 && !(e.modifierFlags & NSEventModifierFlagCommand)) { [self assign:e.keyCode]; return nil; }
        return nil;
    }
    if (e.type == NSEventTypeFlagsChanged && _capCol < 2) {
        /* a modifier key on its own (Shift, Control, Option) can be bound too */
        int code = e.keyCode;
        if (code == 56 || code == 60 || code == 59 || code == 62 || code == 58 || code == 61) [self assign:code];
        return nil;
    }
    return e;
}

- (void)pollPads:(NSTimer *)t {
    if (_capRow < 0 || _capCol < 2) return;
    /* any connected controller may be used to pick a button */
    int n = gamepad_count();
    for (int i = 0; i < n && i < MAXPADS; i++)
        for (int e = 1; e < PE_COUNT; e++) {
            BOOL down = gamepad_pressed(i, e);
            if (down && !_padBaseline[i][e]) {
                /* a generic pad picked for a player still on Automatic/None: use that pad */
                if (gamepad_index_for_player(_player) < 0) gSettings.controller_for[_player] = i;
                [self assign:e];
                return;
            }
            if (!down) _padBaseline[i][e] = NO;
        }
}
@end
