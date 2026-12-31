// The calls src/device.blood makes into the system. linux.c, macos.m and windows.c each implement
// the first group; shared.c holds the rest. Everything that decides what to do lives in Blood.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { SLOTS = 2 }; // The two shortcuts: start/stop and capture.
enum { OK = 0, NO_INPUT = 1, TAKEN = 2, NO_KEY = 3, FAILED = 4, NOT_ALLOWED = 5, NOT_LISTED = 6 };
enum { EVENT_NONE = 0, EVENT_PRESSED = 1, EVENT_INPUT_ERROR = 2 };
enum { MOD_SHIFT_KEY = 1, MOD_CTRL_KEY = 4, MOD_ALT_KEY = 8, MOD_LOGO_KEY = 64 };

int32_t clickity_open(void);
// Sleeps until a wake, a shortcut, or `timeout_ns` (negative waits forever).
void clickity_wait(int64_t timeout_ns);
void clickity_wake(void);
int32_t clickity_next_event(uint32_t *slot);
// Moves a shortcut to a new combination. `keysym` is the X11 name of the key on every system.
// A refusal leaves the previous combination in place.
int32_t clickity_bind(uint32_t slot, uint32_t keysym, uint32_t mods);
int32_t clickity_move_to(int32_t x, int32_t y);
int32_t clickity_click(uint32_t button); // 1 left, 2 middle, 3 right
int32_t clickity_pointer(int32_t *x, int32_t *y);
// Writes what Blood's window code needs to load an embedded font, and returns its length.
int32_t clickity_font(uint32_t index, char *spec, size_t cap);

void clickity_set_window(uint64_t host, uint32_t wake_kind);
void clickity_notify_ui(void);
bool clickity_ui_changed(void);

typedef struct {
    const char *name; // The PostScript name, which is unique for each weight.
    const uint8_t *data;
    size_t len;
} Font;
const Font *embedded_font(uint32_t index);

// Shortcut presses, for systems that report them on a thread other than the engine's.
void count_press(uint32_t slot);
bool take_press(uint32_t *slot);
