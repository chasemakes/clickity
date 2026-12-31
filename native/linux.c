// Linux glue for Clickity: X11 key grabs, pointer input, and the engine's wait. Input goes through
// the wlroots virtual pointer where a compositor offers one (Sway, Hyprland, labwc), else XTest.
#define _GNU_SOURCE
#include <errno.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>
#include <xcb/xkb.h>
#include <xcb/xtest.h>
#include "clickity.h"
#include "protocol/wlr-virtual-pointer-unstable-v1-client-protocol.h"

typedef struct {
    xcb_keycode_t key;
    uint16_t mods;
    bool bound, down;
} Grab;

static struct {
    xcb_connection_t *conn;
    xcb_window_t root;
    uint32_t width, height;
    struct wl_display *wl;
    struct wl_seat *seat;
    struct zwlr_virtual_pointer_manager_v1 *pointers;
    struct zwlr_virtual_pointer_v1 *pointer;
    int wake_fd;
    bool xtest;
    Grab grabs[SLOTS]; // The window's thread changes these while the engine's reads them.
    pthread_mutex_t grabs_lock;
} dev = {.wake_fd = -1, .grabs_lock = PTHREAD_MUTEX_INITIALIZER};

// Grabs match exact modifiers, so each shortcut is also grabbed with NumLock and CapsLock on.
static const uint16_t lock_mods[] = {0, XCB_MOD_MASK_2, XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2 | XCB_MOD_MASK_LOCK};
static const uint16_t used_mods = XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4;
static_assert(XCB_MOD_MASK_SHIFT == MOD_SHIFT_KEY && XCB_MOD_MASK_CONTROL == MOD_CTRL_KEY &&
              XCB_MOD_MASK_1 == MOD_ALT_KEY && XCB_MOD_MASK_4 == MOD_LOGO_KEY);

static bool connected(void) { return dev.conn && !xcb_connection_has_error(dev.conn); }

static void on_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    (void)data, (void)version;
    if (!dev.seat && strcmp(interface, wl_seat_interface.name) == 0)
        dev.seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    if (!dev.pointers && strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0)
        dev.pointers = wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, 1);
}

static void on_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data, (void)registry, (void)name;
}

static const struct wl_registry_listener on_registry = {.global = on_global, .global_remove = on_global_remove};

// Leaves dev.pointer unset where the compositor has no virtual pointer, as on KDE and GNOME.
static void open_virtual_pointer(void) {
    dev.wl = wl_display_connect(NULL);
    if (!dev.wl) return;
    wl_registry_add_listener(wl_display_get_registry(dev.wl), &on_registry, NULL);
    if (wl_display_roundtrip(dev.wl) >= 0 && dev.pointers) {
        dev.pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(dev.pointers, dev.seat);
        wl_display_flush(dev.wl);
        return;
    }
    wl_display_disconnect(dev.wl);
    dev.wl = NULL;
}

int32_t clickity_open(void) {
    dev.wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (dev.wake_fd < 0) return FAILED;
    open_virtual_pointer();

    int screen_ix = 0;
    dev.conn = xcb_connect(NULL, &screen_ix);
    if (!connected()) return NO_INPUT;
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(dev.conn));
    while (screen_ix-- > 0 && screens.rem > 1) xcb_screen_next(&screens);
    dev.root = screens.data->root;
    dev.width = screens.data->width_in_pixels;
    dev.height = screens.data->height_in_pixels;
    uint32_t resizes = XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_change_window_attributes(dev.conn, dev.root, XCB_CW_EVENT_MASK, &resizes);

    const xcb_query_extension_reply_t *xtest = xcb_get_extension_data(dev.conn, &xcb_test_id);
    dev.xtest = xtest && xtest->present;
    // With detectable auto-repeat a held key sends one release, when it is really let go.
    const xcb_query_extension_reply_t *xkb = xcb_get_extension_data(dev.conn, &xcb_xkb_id);
    if (xkb && xkb->present) {
        free(xcb_xkb_use_extension_reply(dev.conn, xcb_xkb_use_extension(dev.conn, 1, 0), NULL));
        uint32_t flag = XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT;
        free(xcb_xkb_per_client_flags_reply(dev.conn,
            xcb_xkb_per_client_flags(dev.conn, XCB_XKB_ID_USE_CORE_KBD, flag, flag, 0, 0, 0), NULL));
    }
    return OK;
}

void clickity_wake(void) {
    uint64_t one = 1;
    (void)!write(dev.wake_fd, &one, sizeof one);
}

void clickity_wait(int64_t timeout_ns) {
    static _Thread_local bool precise;
    if (!precise) {
        prctl(PR_SET_TIMERSLACK, 1UL);
        precise = true;
    }
    struct pollfd fds[2] = {{.fd = dev.wake_fd, .events = POLLIN}, {.fd = -1, .events = POLLIN}};
    if (connected()) {
        xcb_flush(dev.conn);
        fds[1].fd = xcb_get_file_descriptor(dev.conn);
    }
    struct timespec timeout = {.tv_sec = timeout_ns / 1000000000, .tv_nsec = timeout_ns % 1000000000};
    if (ppoll(fds, 2, timeout_ns < 0 ? NULL : &timeout, NULL) > 0 && fds[0].revents) {
        uint64_t count;
        (void)!read(dev.wake_fd, &count, sizeof count);
    }
}

int32_t clickity_next_event(uint32_t *slot) {
    if (!dev.conn) return EVENT_NONE;
    for (;;) {
        xcb_generic_event_t *event = xcb_poll_for_event(dev.conn);
        if (!event) return EVENT_NONE;
        uint8_t type = event->response_type & 0x7f;
        if (type == 0) {
            bool input = ((xcb_generic_error_t *)event)->major_code ==
                xcb_get_extension_data(dev.conn, &xcb_test_id)->major_opcode;
            free(event);
            if (input) return EVENT_INPUT_ERROR;
            continue;
        }
        if (type == XCB_CONFIGURE_NOTIFY) { // The desktop changed size, as when a monitor is connected.
            dev.width = ((xcb_configure_notify_event_t *)event)->width;
            dev.height = ((xcb_configure_notify_event_t *)event)->height;
        }
        xcb_key_press_event_t key = *(xcb_key_press_event_t *)event;
        free(event);
        if (type != XCB_KEY_PRESS && type != XCB_KEY_RELEASE) continue;
        bool pressed = false;
        pthread_mutex_lock(&dev.grabs_lock);
        for (uint32_t i = 0; i < SLOTS && !pressed; i++) {
            Grab *grab = &dev.grabs[i];
            if (!grab->bound || grab->key != key.detail) continue;
            if (type == XCB_KEY_RELEASE) {
                grab->down = false;
            } else if (!grab->down && (key.state & used_mods) == grab->mods) {
                grab->down = pressed = true;
                *slot = i;
            }
        }
        pthread_mutex_unlock(&dev.grabs_lock);
        if (pressed) return EVENT_PRESSED;
    }
}

static xcb_keycode_t find_key(uint32_t keysym) {
    const xcb_setup_t *setup = xcb_get_setup(dev.conn);
    uint8_t count = (uint8_t)(setup->max_keycode - setup->min_keycode + 1);
    xcb_get_keyboard_mapping_reply_t *map = xcb_get_keyboard_mapping_reply(
        dev.conn, xcb_get_keyboard_mapping(dev.conn, setup->min_keycode, count), NULL);
    if (!map) return 0;
    const xcb_keysym_t *syms = xcb_get_keyboard_mapping_keysyms(map);
    xcb_keycode_t found = 0;
    for (uint32_t col = 0; col < map->keysyms_per_keycode && !found; col++)
        for (uint32_t row = 0; row < count && !found; row++)
            if (syms[row * map->keysyms_per_keycode + col] == keysym) found = (xcb_keycode_t)(setup->min_keycode + row);
    free(map);
    return found;
}

static void ungrab(xcb_keycode_t key, uint16_t mods) {
    for (size_t i = 0; i < sizeof lock_mods / sizeof *lock_mods; i++)
        xcb_ungrab_key(dev.conn, key, dev.root, mods | lock_mods[i]);
}

// Grabs the new combination before letting go of the old one, so a refusal changes nothing.
int32_t clickity_bind(uint32_t slot, uint32_t keysym, uint32_t mods) {
    if (!connected()) return NO_INPUT;
    if (slot >= SLOTS) return FAILED;
    xcb_keycode_t key = find_key(keysym);
    if (!key) return NO_KEY;
    Grab *grab = &dev.grabs[slot];
    if (grab->bound && grab->key == key && grab->mods == mods) return OK;

    int32_t result = OK;
    for (size_t i = 0; i < sizeof lock_mods / sizeof *lock_mods; i++) {
        xcb_void_cookie_t cookie = xcb_grab_key_checked(dev.conn, 0, dev.root, (uint16_t)mods | lock_mods[i], key,
                                                        XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
        xcb_generic_error_t *error = xcb_request_check(dev.conn, cookie);
        if (error && result == OK) result = error->error_code == XCB_ACCESS ? TAKEN : FAILED;
        free(error);
    }
    if (result != OK) {
        ungrab(key, (uint16_t)mods);
    } else {
        if (grab->bound) ungrab(grab->key, grab->mods);
        pthread_mutex_lock(&dev.grabs_lock);
        *grab = (Grab){.key = key, .mods = (uint16_t)mods, .bound = true};
        pthread_mutex_unlock(&dev.grabs_lock);
    }
    xcb_flush(dev.conn);
    clickity_wake(); // The replies read above may have brought in events the engine is waiting for.
    return result;
}

static uint32_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static int32_t flush_pointer(void) {
    zwlr_virtual_pointer_v1_frame(dev.pointer);
    // Reading keeps the compositor's few events from filling the socket, and notices errors.
    if (wl_display_prepare_read(dev.wl) == 0) {
        struct pollfd fd = {.fd = wl_display_get_fd(dev.wl), .events = POLLIN};
        if (poll(&fd, 1, 0) > 0) wl_display_read_events(dev.wl);
        else wl_display_cancel_read(dev.wl);
    }
    wl_display_dispatch_pending(dev.wl);
    return wl_display_flush(dev.wl) >= 0 && !wl_display_get_error(dev.wl) ? OK : FAILED;
}

static bool fake_input(uint8_t type, uint8_t detail, int16_t x, int16_t y) {
    if (!connected() || !dev.xtest) return false;
    xcb_test_fake_input(dev.conn, type, detail, XCB_CURRENT_TIME, dev.root, x, y, 0);
    return true;
}

int32_t clickity_move_to(int32_t x, int32_t y) {
    if (dev.pointer && dev.width && dev.height) {
        // Coordinates come from the X11 screen, which spans the whole output layout.
        uint32_t px = x < 0 ? 0 : (uint32_t)x, py = y < 0 ? 0 : (uint32_t)y;
        zwlr_virtual_pointer_v1_motion_absolute(dev.pointer, now_ms(), px < dev.width ? px : dev.width - 1,
                                                py < dev.height ? py : dev.height - 1, dev.width, dev.height);
        return flush_pointer();
    }
    if (x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX) return FAILED;
    return fake_input(XCB_MOTION_NOTIFY, 0, (int16_t)x, (int16_t)y) ? OK : NO_INPUT;
}

int32_t clickity_click(uint32_t button) {
    if (dev.pointer) {
        uint32_t code = button == 1 ? BTN_LEFT : button == 2 ? BTN_MIDDLE : BTN_RIGHT;
        zwlr_virtual_pointer_v1_button(dev.pointer, now_ms(), code, WL_POINTER_BUTTON_STATE_PRESSED);
        zwlr_virtual_pointer_v1_frame(dev.pointer);
        zwlr_virtual_pointer_v1_button(dev.pointer, now_ms(), code, WL_POINTER_BUTTON_STATE_RELEASED);
        return flush_pointer();
    }
    if (!fake_input(XCB_BUTTON_PRESS, (uint8_t)button, 0, 0)) return NO_INPUT;
    fake_input(XCB_BUTTON_RELEASE, (uint8_t)button, 0, 0);
    return xcb_flush(dev.conn) > 0 ? OK : FAILED;
}

int32_t clickity_pointer(int32_t *x, int32_t *y) {
    if (!connected()) return NO_INPUT;
    xcb_query_pointer_reply_t *at =
        xcb_query_pointer_reply(dev.conn, xcb_query_pointer(dev.conn, dev.root), NULL);
    if (!at) return FAILED;
    *x = at->root_x;
    *y = at->root_y;
    free(at);
    return OK;
}

// The window code loads fonts by path only, so an embedded font is served from memory through /proc.
// The descriptor stays open for the life of the process: glyphs are read from it on demand.
int32_t clickity_font(uint32_t index, char *spec, size_t cap) {
    const Font *font = embedded_font(index);
    int fd = font ? memfd_create(font->name, MFD_CLOEXEC) : -1;
    if (fd < 0) return 0;
    for (size_t done = 0; done < font->len;) {
        ssize_t n = write(fd, font->data + done, font->len - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            close(fd);
            return 0;
        }
        done += (size_t)n;
    }
    int len = snprintf(spec, cap, "/proc/self/fd/%d", fd);
    return len > 0 && (size_t)len < cap ? len : 0;
}
