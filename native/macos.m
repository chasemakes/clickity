// macOS glue for Clickity: Carbon shortcuts, Quartz pointer input, and the engine's wait.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <CoreText/CoreText.h>
#include <pthread.h>
#include <sys/event.h>
#include <time.h>
#include "clickity.h"

enum { SIGNATURE = 'Clky', WAKE = 1, DEADLINE = 2 };

static struct {
    int queue;
    EventHotKeyRef keys[SLOTS];
    uint32_t codes[SLOTS], mods[SLOTS];
    double double_click_seconds;
    // The rest belongs to the engine's thread.
    id<NSObject> running;
    CGPoint target;
    bool has_target, allowed;
    uint32_t last_button;
    CGPoint last_at;
    uint64_t last_ns;
    int64_t click_count;
} dev = {.queue = -1};

// Carbon delivers shortcuts on the main thread, through the window's event loop.
static OSStatus on_shortcut(EventHandlerCallRef next, EventRef event, void *data) {
    (void)next, (void)data;
    EventHotKeyID key;
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof key, NULL, &key) != noErr ||
        key.signature != SIGNATURE)
        return eventNotHandledErr;
    count_press(key.id);
    return noErr;
}

int32_t clickity_open(void) {
    dev.queue = kqueue();
    struct kevent wake;
    EV_SET(&wake, WAKE, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (dev.queue < 0 || kevent(dev.queue, &wake, 1, NULL, 0, NULL) < 0) return FAILED;
    @autoreleasepool {
        dev.double_click_seconds = NSEvent.doubleClickInterval;
    }
    EventTypeSpec pressed = {kEventClassKeyboard, kEventHotKeyPressed};
    return InstallApplicationEventHandler(on_shortcut, 1, &pressed, NULL, NULL) == noErr ? OK : FAILED;
}

void clickity_wake(void) {
    struct kevent wake;
    EV_SET(&wake, WAKE, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    kevent(dev.queue, &wake, 1, NULL, 0, NULL);
}

// App Nap would stretch the engine's timers while another app is in front, which is where a click
// run spends its time.
static void prevent_app_nap(bool running) {
    if (running == (dev.running != nil)) return;
    @autoreleasepool {
        if (running) {
            dev.running = [NSProcessInfo.processInfo
                beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                  reason:@"Clicking"];
        } else {
            [NSProcessInfo.processInfo endActivity:dev.running];
            dev.running = nil;
        }
    }
}

void clickity_wait(int64_t timeout_ns) {
    static _Thread_local bool raised;
    if (!raised) {
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
        raised = true;
    }
    prevent_app_nap(timeout_ns >= 0);
    if (timeout_ns == 0) return;
    struct kevent deadline, event;
    EV_SET(&deadline, DEADLINE, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_NSECONDS | NOTE_CRITICAL, timeout_ns, NULL);
    kevent(dev.queue, &deadline, timeout_ns > 0, &event, 1, NULL);
}

int32_t clickity_next_event(uint32_t *slot) { return take_press(slot) ? EVENT_PRESSED : EVENT_NONE; }

// The key that types `character` in the current layout, with or without Shift.
static int find_character(uint32_t character) {
    TISInputSourceRef source = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    if (!source) return -1;
    CFDataRef data = TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
    int found = -1;
    for (UInt32 shift = 0; data && shift <= 1 && found < 0; shift++) {
        for (UInt16 code = 0; code <= kVK_ANSI_Grave && found < 0; code++) {
            UInt32 dead = 0;
            UniCharCount len = 0;
            UniChar typed[4];
            if (UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(data), code, kUCKeyActionDisplay,
                               shift ? shiftKey >> 8 : 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4,
                               &len, typed) == noErr && len == 1 && typed[0] == character)
                found = code;
        }
    }
    CFRelease(source);
    return found;
}

static int find_key(uint32_t keysym) {
    static const uint16_t function_keys[] = {
        kVK_F1,  kVK_F2,  kVK_F3,  kVK_F4,  kVK_F5,  kVK_F6,  kVK_F7,  kVK_F8,  kVK_F9,  kVK_F10,
        kVK_F11, kVK_F12, kVK_F13, kVK_F14, kVK_F15, kVK_F16, kVK_F17, kVK_F18, kVK_F19, kVK_F20,
    };
    if (keysym >= 0xffbe && keysym < 0xffbe + sizeof function_keys / sizeof *function_keys)
        return function_keys[keysym - 0xffbe];
    switch (keysym) {
        case 0x20: return kVK_Space;
        case 0xff09: return kVK_Tab;
        case 0xff0d: return kVK_Return;
        case 0xff50: return kVK_Home;
        case 0xff51: return kVK_LeftArrow;
        case 0xff52: return kVK_UpArrow;
        case 0xff53: return kVK_RightArrow;
        case 0xff54: return kVK_DownArrow;
        case 0xff55: return kVK_PageUp;
        case 0xff56: return kVK_PageDown;
        case 0xff57: return kVK_End;
        case 0xff63: return kVK_Help; // Where Insert sits on a full-size keyboard.
        default: return keysym < 0x80 ? find_character(keysym) : -1;
    }
}

int32_t clickity_bind(uint32_t slot, uint32_t keysym, uint32_t mods) {
    if (slot >= SLOTS) return FAILED;
    int code = find_key(keysym);
    if (code < 0) return NO_KEY;
    if (dev.keys[slot] && dev.codes[slot] == (uint32_t)code && dev.mods[slot] == mods) return OK;
    UInt32 carbon = (mods & MOD_SHIFT_KEY ? shiftKey : 0) | (mods & MOD_CTRL_KEY ? controlKey : 0) |
                    (mods & MOD_ALT_KEY ? optionKey : 0) | (mods & MOD_LOGO_KEY ? cmdKey : 0);
    EventHotKeyRef key = NULL;
    OSStatus status = RegisterEventHotKey((UInt32)code, carbon, (EventHotKeyID){SIGNATURE, slot},
                                          GetApplicationEventTarget(), 0, &key);
    if (status != noErr || !key) return status == eventHotKeyExistsErr ? TAKEN : FAILED;
    if (dev.keys[slot]) UnregisterEventHotKey(dev.keys[slot]);
    dev.keys[slot] = key;
    dev.codes[slot] = (uint32_t)code;
    dev.mods[slot] = mods;
    return OK;
}

// macOS drops clicks from an app that may not send them and reports nothing, so check first. The
// check is repeated after a pause in clicking, to notice a permission that has been taken away. One
// given while Clickity is open is not noticed until it is reopened.
static int32_t permission(uint64_t now) {
    if (dev.allowed && now - dev.last_ns <= NSEC_PER_SEC) return OK;
    dev.allowed = CGPreflightPostEventAccess();
    if (dev.allowed) return OK;
    @autoreleasepool {
        // Lists Clickity among the apps that asked. Before macOS 27.3 it also opens a prompt.
        AXIsProcessTrustedWithOptions(
            (__bridge CFDictionaryRef)@{(__bridge NSString *)kAXTrustedCheckOptionPrompt : @YES});
        if (@available(macOS 27.3, *)) {
            [NSWorkspace.sharedWorkspace
                openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
            return NOT_LISTED;
        }
    }
    return NOT_ALLOWED;
}

static bool pointer_at(CGPoint *at) {
    CGEventRef event = CGEventCreate(NULL);
    if (!event) return false;
    *at = CGEventGetLocation(event);
    CFRelease(event);
    return true;
}

int32_t clickity_move_to(int32_t x, int32_t y) {
    int32_t permitted = permission(clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
    if (permitted != OK) return permitted;
    // The click that follows names this point itself, as the pointer moves there a little later.
    dev.target = CGPointMake(x, y);
    CGEventRef move = CGEventCreateMouseEvent(NULL, kCGEventMouseMoved, dev.target, kCGMouseButtonLeft);
    if (!move) return FAILED;
    dev.has_target = true;
    CGEventPost(kCGHIDEventTap, move);
    CFRelease(move);
    return OK;
}

int32_t clickity_click(uint32_t button) {
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    int32_t permitted = permission(now);
    if (permitted != OK) return permitted;
    CGPoint at = dev.target;
    if (!dev.has_target && !pointer_at(&at)) return FAILED;
    dev.has_target = false;

    // Apps read double clicks from this count rather than working them out themselves.
    bool again = button == dev.last_button && (double)(now - dev.last_ns) / NSEC_PER_SEC < dev.double_click_seconds &&
                 fabs(at.x - dev.last_at.x) < 5 && fabs(at.y - dev.last_at.y) < 5;
    dev.click_count = again ? dev.click_count + 1 : 1;
    dev.last_button = button;
    dev.last_at = at;
    dev.last_ns = now;

    CGMouseButton which = button == 1 ? kCGMouseButtonLeft : button == 2 ? kCGMouseButtonCenter : kCGMouseButtonRight;
    CGEventType press = button == 1 ? kCGEventLeftMouseDown : button == 2 ? kCGEventOtherMouseDown : kCGEventRightMouseDown;
    CGEventType release = button == 1 ? kCGEventLeftMouseUp : button == 2 ? kCGEventOtherMouseUp : kCGEventRightMouseUp;
    CGEventRef down = CGEventCreateMouseEvent(NULL, press, at, which);
    CGEventRef up = CGEventCreateMouseEvent(NULL, release, at, which);
    if (down && up) {
        CGEventSetIntegerValueField(down, kCGMouseEventClickState, dev.click_count);
        CGEventSetIntegerValueField(up, kCGMouseEventClickState, dev.click_count);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
    }
    int32_t result = down && up ? OK : FAILED;
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    return result;
}

int32_t clickity_pointer(int32_t *x, int32_t *y) {
    CGPoint at;
    if (!pointer_at(&at)) return FAILED;
    *x = (int32_t)floor(at.x);
    *y = (int32_t)floor(at.y);
    return OK;
}

// Registers the font for this process only, so it can be loaded by name.
int32_t clickity_font(uint32_t index, char *spec, size_t cap) {
    const Font *font = embedded_font(index);
    if (!font) return 0;
    CFDataRef data = CFDataCreateWithBytesNoCopy(NULL, font->data, (CFIndex)font->len, kCFAllocatorNull);
    CTFontDescriptorRef face = data ? CTFontManagerCreateFontDescriptorFromData(data) : NULL;
    if (data) CFRelease(data);
    if (!face) return 0;
    const void *faces[] = {face};
    CFArrayRef list = CFArrayCreate(NULL, faces, 1, &kCFTypeArrayCallBacks);
    CTFontManagerRegisterFontDescriptors(list, kCTFontManagerScopeProcess, true, NULL);
    CFRelease(list);
    CFRelease(face);
    int len = snprintf(spec, cap, "%s", font->name);
    return len > 0 && (size_t)len < cap ? len : 0;
}
