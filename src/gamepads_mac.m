/* Multivania. Copyright (C) 2026 the Multivania contributors.
   SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY. */
// One list of game controllers for the whole app.
//
// Controllers macOS knows (Xbox, PlayStation, Switch Pro, MFi...) come from the
// GameController framework. Everything else that calls itself a gamepad or
// joystick over USB/Bluetooth HID (generic USB pads, SNES-style pads, arcade
// sticks, 8BitDo in D-input mode, ...) is read directly through IOKit, so it
// shows up in Settings and works in game too.
#import "settings_mac.h"
#import <IOKit/hid/IOHIDManager.h>
#import <IOKit/hid/IOHIDKeys.h>

NSString *const GamepadsChangedNotification = @"GamepadsChangedNotification";

#define MAX_HID 8
#define HID_BUTTONS 32

typedef struct {
    IOHIDDeviceRef dev;          /* NULL = free slot */
    char name[96];
    int vendor, product;
    uint8_t button[HID_BUTTONS];
    float axis[6];               /* X Y Z Rx Ry Rz, -1..1 */
    int hat;                     /* 0-7 clockwise from up, -1 = centred */
    uint8_t dpad[4];             /* separate d-pad usages: up down right left */
    BOOL rightStickIsRxRy;
} HidPad;

static HidPad gHid[MAX_HID];
static IOHIDManagerRef gManager;

static void post_changed(void) {
    [[NSNotificationCenter defaultCenter] postNotificationName:GamepadsChangedNotification object:nil];
}

static HidPad *find(IOHIDDeviceRef d) {
    for (int i = 0; i < MAX_HID; i++) if (gHid[i].dev == d) return &gHid[i];
    return NULL;
}

static int int_prop(IOHIDDeviceRef d, CFStringRef key) {
    CFTypeRef v = IOHIDDeviceGetProperty(d, key);
    int n = 0;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &n);
    return n;
}

static void device_added(void *ctx, IOReturn r, void *sender, IOHIDDeviceRef d) {
    if (find(d)) return;
    HidPad *p = NULL;
    for (int i = 0; i < MAX_HID; i++) if (!gHid[i].dev) { p = &gHid[i]; break; }
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->dev = d;
    p->hat = -1;
    p->vendor = int_prop(d, CFSTR(kIOHIDVendorIDKey));
    p->product = int_prop(d, CFSTR(kIOHIDProductIDKey));
    CFTypeRef nm = IOHIDDeviceGetProperty(d, CFSTR(kIOHIDProductKey));
    if (nm && CFGetTypeID(nm) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)nm, p->name, sizeof p->name, kCFStringEncodingUTF8);
    if (!p->name[0]) snprintf(p->name, sizeof p->name, "USB Gamepad %04X:%04X", p->vendor, p->product);

    /* right stick: Rx/Ry on Xbox-style layouts, otherwise Z/Rz (most D-input pads) */
    BOOL rx = NO, ry = NO;
    CFArrayRef els = IOHIDDeviceCopyMatchingElements(d, NULL, kIOHIDOptionsTypeNone);
    if (els) {
        for (CFIndex i = 0; i < CFArrayGetCount(els); i++) {
            IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(els, i);
            if (IOHIDElementGetUsagePage(e) != kHIDPage_GenericDesktop) continue;
            if (IOHIDElementGetUsage(e) == kHIDUsage_GD_Rx) rx = YES;
            if (IOHIDElementGetUsage(e) == kHIDUsage_GD_Ry) ry = YES;
        }
        CFRelease(els);
    }
    p->rightStickIsRxRy = rx && ry;
    post_changed();
}

static void device_removed(void *ctx, IOReturn r, void *sender, IOHIDDeviceRef d) {
    HidPad *p = find(d);
    if (!p) return;
    memset(p, 0, sizeof *p);
    post_changed();
}

static float norm(IOHIDElementRef e, CFIndex v) {
    CFIndex lo = IOHIDElementGetLogicalMin(e), hi = IOHIDElementGetLogicalMax(e);
    if (hi <= lo) return 0;
    float f = (float)(v - lo) / (float)(hi - lo) * 2.0f - 1.0f;
    return f < -1 ? -1 : f > 1 ? 1 : f;
}

static void input_value(void *ctx, IOReturn r, void *sender, IOHIDValueRef val) {
    IOHIDElementRef e = IOHIDValueGetElement(val);
    HidPad *p = find(IOHIDElementGetDevice(e));
    if (!p) return;
    uint32_t page = IOHIDElementGetUsagePage(e), usage = IOHIDElementGetUsage(e);
    CFIndex v = IOHIDValueGetIntegerValue(val);
    if (page == kHIDPage_Button) {
        if (usage >= 1 && usage <= HID_BUTTONS) p->button[usage - 1] = v != 0;
        return;
    }
    if (page != kHIDPage_GenericDesktop) return;
    switch (usage) {
    case kHIDUsage_GD_X: case kHIDUsage_GD_Y: case kHIDUsage_GD_Z:
    case kHIDUsage_GD_Rx: case kHIDUsage_GD_Ry: case kHIDUsage_GD_Rz:
        p->axis[usage - kHIDUsage_GD_X] = norm(e, v);
        break;
    case kHIDUsage_GD_Hatswitch: {
        CFIndex lo = IOHIDElementGetLogicalMin(e), hi = IOHIDElementGetLogicalMax(e);
        CFIndex n = hi - lo + 1, k = v - lo;
        if (k < 0 || k >= n) p->hat = -1;
        else if (n == 8) p->hat = (int)k;
        else if (n == 4) p->hat = (int)k * 2;
        else p->hat = -1;
        break;
    }
    case kHIDUsage_GD_DPadUp: p->dpad[0] = v != 0; break;
    case kHIDUsage_GD_DPadDown: p->dpad[1] = v != 0; break;
    case kHIDUsage_GD_DPadRight: p->dpad[2] = v != 0; break;
    case kHIDUsage_GD_DPadLeft: p->dpad[3] = v != 0; break;
    }
}

static CFDictionaryRef match(int usage) {
    NSDictionary *d = @{ @kIOHIDDeviceUsagePageKey: @(kHIDPage_GenericDesktop), @kIOHIDDeviceUsageKey: @(usage) };
    return (CFDictionaryRef)CFBridgingRetain(d);
}

void gamepads_start(void) {
    if (gManager) return;
    gManager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    CFDictionaryRef m[3] = { match(kHIDUsage_GD_GamePad), match(kHIDUsage_GD_Joystick), match(kHIDUsage_GD_MultiAxisController) };
    CFArrayRef arr = CFArrayCreate(kCFAllocatorDefault, (const void **)m, 3, &kCFTypeArrayCallBacks);
    IOHIDManagerSetDeviceMatchingMultiple(gManager, arr);
    CFRelease(arr);
    for (int i = 0; i < 3; i++) CFRelease(m[i]);
    IOHIDManagerRegisterDeviceMatchingCallback(gManager, device_added, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(gManager, device_removed, NULL);
    IOHIDManagerRegisterInputValueCallback(gManager, input_value, NULL);
    IOHIDManagerScheduleWithRunLoop(gManager, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
    IOHIDManagerOpen(gManager, kIOHIDOptionsTypeNone);

    void (^gc)(NSNotification *) = ^(NSNotification *n) { post_changed(); };
    [[NSNotificationCenter defaultCenter] addObserverForName:GCControllerDidConnectNotification object:nil queue:nil usingBlock:gc];
    [[NSNotificationCenter defaultCenter] addObserverForName:GCControllerDidDisconnectNotification object:nil queue:nil usingBlock:gc];
}

// ---------------------------------------------------------------- the combined list
static NSArray<GCController *> *gc_pads(void) {
    NSMutableArray *a = [NSMutableArray array];
    for (GCController *c in [GCController controllers])
        if (c.extendedGamepad || c.microGamepad) [a addObject:c];
    return a;
}

/* HID devices that GameController already handles would otherwise be listed twice */
static BOOL hid_is_duplicate(const HidPad *p, NSArray<GCController *> *gcs) {
    if (!gcs.count) return NO;
    NSString *n = [NSString stringWithUTF8String:p->name] ?: @"";
    for (GCController *c in gcs) {
        NSString *v = c.vendorName ?: @"";
        if (v.length && ([n caseInsensitiveCompare:v] == NSOrderedSame || [n localizedCaseInsensitiveContainsString:v] ||
                         [v localizedCaseInsensitiveContainsString:n]))
            return YES;
    }
    /* Microsoft, Sony and Nintendo pads are all supported by GameController */
    return p->vendor == 0x045E || p->vendor == 0x054C || p->vendor == 0x057E;
}

typedef struct { __unsafe_unretained GCController *gc; HidPad *hid; } PadRef;

static PadRef pad_at(int i) {
    PadRef r = { nil, NULL };
    if (i < 0) return r;
    NSArray<GCController *> *gcs = gc_pads();
    if ((NSUInteger)i < gcs.count) { r.gc = gcs[(NSUInteger)i]; return r; }
    int k = i - (int)gcs.count;
    for (int j = 0; j < MAX_HID; j++) {
        if (!gHid[j].dev || hid_is_duplicate(&gHid[j], gcs)) continue;
        if (k-- == 0) { r.hid = &gHid[j]; return r; }
    }
    return r;
}

int gamepad_count(void) {
    NSArray<GCController *> *gcs = gc_pads();
    int n = (int)gcs.count;
    for (int j = 0; j < MAX_HID; j++) if (gHid[j].dev && !hid_is_duplicate(&gHid[j], gcs)) n++;
    return n;
}

NSString *gamepad_name(int i) {
    PadRef r = pad_at(i);
    if (r.gc) return r.gc.vendorName ?: @"Gamepad";
    if (r.hid) return [NSString stringWithUTF8String:r.hid->name] ?: @"Gamepad";
    return nil;
}

BOOL gamepad_is_generic(int i) { return pad_at(i).hid != NULL; }

static BOOL gc_pressed(GCController *c, int e) {
    if (c.extendedGamepad) return pad_element_pressed(c.extendedGamepad, e);
    GCMicroGamepad *m = c.microGamepad;
    if (!m) return NO;
    switch (e) {
    case PE_A: return m.buttonA.pressed;
    case PE_X: return m.buttonX.pressed;
    case PE_MENU: return m.buttonMenu.pressed;
    case PE_DUP: return m.dpad.up.pressed;
    case PE_DDOWN: return m.dpad.down.pressed;
    case PE_DLEFT: return m.dpad.left.pressed;
    case PE_DRIGHT: return m.dpad.right.pressed;
    }
    return NO;
}

/* hat value 0-7, clockwise from up */
static BOOL hat_has(int hat, int dir) {   /* dir: 0 up 2 right 4 down 6 left */
    if (hat < 0) return NO;
    int d = (hat - dir + 8) % 8;
    return d == 0 || d == 1 || d == 7;
}

/* generic pads: button N lands on the Nth bindable button, in this order */
static const int kGenericButtonOrder[] = { PE_A, PE_B, PE_X, PE_Y, PE_LB, PE_RB, PE_LT, PE_RT, PE_OPTIONS, PE_MENU, PE_L3, PE_R3 };
#define NGEN ((int)(sizeof kGenericButtonOrder / sizeof kGenericButtonOrder[0]))

static int generic_button_number(int e) {
    for (int i = 0; i < NGEN; i++) if (kGenericButtonOrder[i] == e) return i + 1;
    return 0;
}

static BOOL hid_pressed(const HidPad *p, int e) {
    int b = generic_button_number(e);
    if (b) return p->button[b - 1];
    float rx = p->rightStickIsRxRy ? p->axis[3] : p->axis[2];
    float ry = p->rightStickIsRxRy ? p->axis[4] : p->axis[5];
    switch (e) {
    case PE_DUP: return hat_has(p->hat, 0) || p->dpad[0];
    case PE_DDOWN: return hat_has(p->hat, 4) || p->dpad[1];
    case PE_DRIGHT: return hat_has(p->hat, 2) || p->dpad[2];
    case PE_DLEFT: return hat_has(p->hat, 6) || p->dpad[3];
    case PE_LSUP: return p->axis[1] < -0.5f;          /* HID Y grows downward */
    case PE_LSDOWN: return p->axis[1] > 0.5f;
    case PE_LSLEFT: return p->axis[0] < -0.5f;
    case PE_LSRIGHT: return p->axis[0] > 0.5f;
    case PE_RSUP: return ry < -0.5f;
    case PE_RSDOWN: return ry > 0.5f;
    case PE_RSLEFT: return rx < -0.5f;
    case PE_RSRIGHT: return rx > 0.5f;
    }
    return NO;
}

BOOL gamepad_pressed(int i, int e) {
    PadRef r = pad_at(i);
    if (r.gc) return gc_pressed(r.gc, e);
    if (r.hid) return hid_pressed(r.hid, e);
    return NO;
}

NSString *gamepad_element_label(int e, BOOL generic) {
    if (!generic) return pad_element_name(e);
    int b = generic_button_number(e);
    if (b) return [NSString stringWithFormat:@"Button %d", b];
    static NSString *const n[] = { @"D-pad ↑", @"D-pad ↓", @"D-pad ←", @"D-pad →", @"Stick ↑", @"Stick ↓", @"Stick ←",
                                   @"Stick →", @"Stick 2 ↑", @"Stick 2 ↓", @"Stick 2 ←", @"Stick 2 →" };
    if (e >= PE_DUP && e <= PE_RSRIGHT) return n[e - PE_DUP];
    return pad_element_name(e);
}

/* which controller a player reads from: -1 = none */
int gamepad_index_for_player(int p) {
    int idx = gSettings.controller_for[p];
    if (idx == PAD_NONE) return -1;
    if (idx == PAD_AUTO) idx = p;
    return idx < gamepad_count() ? idx : -1;
}
