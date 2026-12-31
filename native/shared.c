// The parts of the native layer that are the same on every system.
#include <stdatomic.h>
#include "clickity.h"

// Blood's window code, which may be called from any thread. It ignores a window that is gone.
uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);

static _Atomic uint64_t window;
static _Atomic uint32_t window_wake_kind;
static atomic_bool ui_changed;

void clickity_set_window(uint64_t host, uint32_t wake_kind) {
    atomic_store(&window_wake_kind, wake_kind);
    atomic_store(&window, host);
}

// Wakes the window's loop, which then asks clickity_ui_changed. One wake is enough until it has.
void clickity_notify_ui(void) {
    if (!atomic_exchange(&ui_changed, true))
        blood_ui_post_event(atomic_load(&window), atomic_load(&window_wake_kind), 0, -1, 0);
}

bool clickity_ui_changed(void) { return atomic_exchange(&ui_changed, false); }

// Presses in the order they came: capturing a point and then starting is not the same the other way
// round. One thread adds them and the engine's takes them.
enum { WAITING_MAX = 64 };
static uint32_t waiting[WAITING_MAX];
static _Atomic uint32_t added, taken;

void add_press(uint32_t slot) {
    uint32_t end = atomic_load(&added);
    if (slot >= SLOTS || end - atomic_load(&taken) == WAITING_MAX) return;
    waiting[end % WAITING_MAX] = slot;
    atomic_store(&added, end + 1);
    clickity_wake();
}

bool take_press(uint32_t *slot) {
    uint32_t next = atomic_load(&taken);
    if (next == atomic_load(&added)) return false;
    *slot = waiting[next % WAITING_MAX];
    atomic_store(&taken, next + 1);
    return true;
}

static const uint8_t manrope_400[] = {
#embed "../assets/fonts/Manrope-400.ttf"
};
static const uint8_t manrope_620[] = {
#embed "../assets/fonts/Manrope-620.ttf"
};
static const uint8_t manrope_650[] = {
#embed "../assets/fonts/Manrope-650.ttf"
};
static const uint8_t manrope_700[] = {
#embed "../assets/fonts/Manrope-700.ttf"
};
static const uint8_t manrope_740[] = {
#embed "../assets/fonts/Manrope-740.ttf"
};
static const uint8_t manrope_760[] = {
#embed "../assets/fonts/Manrope-760.ttf"
};
static const uint8_t manrope_780[] = {
#embed "../assets/fonts/Manrope-780.ttf"
};
static const uint8_t manrope_800[] = {
#embed "../assets/fonts/Manrope-800.ttf"
};
static const uint8_t roboto_620[] = {
#embed "../assets/fonts/RobotoCondensed-620.ttf"
};
static const uint8_t roboto_650[] = {
#embed "../assets/fonts/RobotoCondensed-650.ttf"
};

// In the order of clickity.theme.Face.
static const Font fonts[] = {
    {"Manrope-W400", manrope_400, sizeof manrope_400},
    {"Manrope-W620", manrope_620, sizeof manrope_620},
    {"Manrope-W650", manrope_650, sizeof manrope_650},
    {"Manrope-W700", manrope_700, sizeof manrope_700},
    {"Manrope-W740", manrope_740, sizeof manrope_740},
    {"Manrope-W760", manrope_760, sizeof manrope_760},
    {"Manrope-W780", manrope_780, sizeof manrope_780},
    {"Manrope-W800", manrope_800, sizeof manrope_800},
    {"RobotoCondensed-W620", roboto_620, sizeof roboto_620},
    {"RobotoCondensed-W650", roboto_650, sizeof roboto_650},
};

const Font *embedded_font(uint32_t index) {
    return index < sizeof fonts / sizeof *fonts ? &fonts[index] : NULL;
}
