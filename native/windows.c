// Windows glue for Clickity: registered shortcuts, SendInput, and the engine's wait.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "clickity.h"

enum { BIND = WM_APP };

static struct {
    HANDLE wake, timer;
    HWND keys;
    // The rest belongs to the shortcut thread.
    struct {
        UINT key, mods;
        int id;
    } bound[SLOTS];
} dev;

// Registers the new combination before letting go of the old one, so a refusal changes nothing.
static LRESULT bind_key(HWND window, uint32_t slot, UINT key, UINT mods) {
    if (dev.bound[slot].key == key && dev.bound[slot].mods == mods) return OK;
    int id = dev.bound[slot].id == (int)slot + 1 ? (int)slot + 1 + SLOTS : (int)slot + 1;
    if (!RegisterHotKey(window, id, mods | MOD_NOREPEAT, key))
        return GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED ? TAKEN : FAILED;
    if (dev.bound[slot].id) UnregisterHotKey(window, dev.bound[slot].id);
    dev.bound[slot].key = key;
    dev.bound[slot].mods = mods;
    dev.bound[slot].id = id;
    return OK;
}

static LRESULT CALLBACK on_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_HOTKEY) {
        count_press((uint32_t)(wparam - 1) % SLOTS);
        return 0;
    }
    if (message == BIND) return bind_key(window, (uint32_t)wparam, LOWORD(lparam), HIWORD(lparam));
    return DefWindowProcW(window, message, wparam, lparam);
}

// Shortcuts belong to the thread that registers them, so they get one that is never busy.
static DWORD WINAPI run_shortcuts(void *ready) {
    WNDCLASSW class = {.lpfnWndProc = on_message, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"ClickityShortcuts"};
    RegisterClassW(&class);
    dev.keys = CreateWindowExW(0, class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, class.hInstance, NULL);
    SetEvent(ready);
    MSG message;
    while (dev.keys && GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    return 0;
}

int32_t clickity_open(void) {
    // Windows may slow the timers of an app whose window is covered, as Clickity's often is.
    PROCESS_POWER_THROTTLING_STATE full_speed = {
        .Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION,
        .ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION,
    };
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &full_speed, sizeof full_speed);

    dev.wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    dev.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!dev.timer) dev.timer = CreateWaitableTimerW(NULL, FALSE, NULL); // Before Windows 10 version 1803.
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!dev.wake || !dev.timer || !ready) return FAILED;
    HANDLE thread = CreateThread(NULL, 0, run_shortcuts, ready, 0, NULL);
    if (thread) {
        WaitForSingleObject(ready, INFINITE);
        CloseHandle(thread);
    }
    CloseHandle(ready);
    return dev.keys ? OK : FAILED;
}

void clickity_wake(void) { SetEvent(dev.wake); }

void clickity_wait(int64_t timeout_ns) {
    static _Thread_local bool raised;
    if (!raised) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        raised = true;
    }
    HANDLE handles[] = {dev.wake, dev.timer};
    LARGE_INTEGER due = {.QuadPart = -(timeout_ns / 100)};
    bool timed = timeout_ns >= 0 && SetWaitableTimer(dev.timer, &due, 0, NULL, NULL, FALSE);
    DWORD limit = timed || timeout_ns < 0 ? INFINITE : (DWORD)min(timeout_ns / 1000000, 60000);
    WaitForMultipleObjects(timed ? 2 : 1, handles, FALSE, limit);
}

int32_t clickity_next_event(uint32_t *slot) { return take_press(slot) ? EVENT_PRESSED : EVENT_NONE; }

static UINT find_key(uint32_t keysym) {
    if (keysym >= 'a' && keysym <= 'z') return keysym - 'a' + 'A';
    if (keysym >= '0' && keysym <= '9') return keysym;
    if (keysym >= 0xffbe && keysym < 0xffbe + 24) return VK_F1 + (keysym - 0xffbe);
    switch (keysym) {
        case 0x20: return VK_SPACE;
        case 0xff09: return VK_TAB;
        case 0xff0d: return VK_RETURN;
        case 0xff50: return VK_HOME;
        case 0xff51: return VK_LEFT;
        case 0xff52: return VK_UP;
        case 0xff53: return VK_RIGHT;
        case 0xff54: return VK_DOWN;
        case 0xff55: return VK_PRIOR;
        case 0xff56: return VK_NEXT;
        case 0xff57: return VK_END;
        case 0xff63: return VK_INSERT;
        default: return 0;
    }
}

int32_t clickity_bind(uint32_t slot, uint32_t keysym, uint32_t mods) {
    if (!dev.keys) return NO_INPUT;
    if (slot >= SLOTS) return FAILED;
    UINT key = find_key(keysym);
    if (!key) return NO_KEY;
    UINT flags = (mods & MOD_SHIFT_KEY ? MOD_SHIFT : 0) | (mods & MOD_CTRL_KEY ? MOD_CONTROL : 0) |
                 (mods & MOD_ALT_KEY ? MOD_ALT : 0) | (mods & MOD_LOGO_KEY ? MOD_WIN : 0);
    return (int32_t)SendMessageW(dev.keys, BIND, slot, MAKELPARAM(key, flags));
}

int32_t clickity_move_to(int32_t x, int32_t y) { return SetCursorPos(x, y) ? OK : FAILED; }

int32_t clickity_click(uint32_t button) {
    // Windows swaps the main buttons of sent input too, for people who use the mouse left-handed.
    if (button != 2 && GetSystemMetrics(SM_SWAPBUTTON)) button = 4 - button;
    DWORD down = button == 1 ? MOUSEEVENTF_LEFTDOWN : button == 2 ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_RIGHTDOWN;
    DWORD up = button == 1 ? MOUSEEVENTF_LEFTUP : button == 2 ? MOUSEEVENTF_MIDDLEUP : MOUSEEVENTF_RIGHTUP;
    INPUT inputs[] = {{.type = INPUT_MOUSE, .mi.dwFlags = down}, {.type = INPUT_MOUSE, .mi.dwFlags = up}};
    return SendInput(2, inputs, sizeof *inputs) == 2 ? OK : FAILED;
}

int32_t clickity_pointer(int32_t *x, int32_t *y) {
    POINT at;
    if (!GetCursorPos(&at)) return FAILED;
    *x = at.x;
    *y = at.y;
    return OK;
}

static bool holds(const wchar_t *path, const Font *font) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    bool same = GetFileSizeEx(file, &size) && (size_t)size.QuadPart == font->len;
    for (size_t done = 0; same && done < font->len;) {
        uint8_t part[16384];
        DWORD got = 0;
        same = ReadFile(file, part, sizeof part, &got, NULL) && got && !memcmp(part, font->data + done, got);
        done += got;
    }
    CloseHandle(file);
    return same;
}

static bool store(const wchar_t *path, const Font *font) {
    if (holds(path, font)) return true;
    // Written beside the final name first, so another copy of Clickity never reads half a font.
    wchar_t part[MAX_PATH];
    if (swprintf(part, MAX_PATH, L"%ls.%lu", path, GetCurrentProcessId()) < 0) return false;
    HANDLE file = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool written = WriteFile(file, font->data, (DWORD)font->len, &put, NULL) && put == font->len;
    CloseHandle(file);
    if (written && MoveFileExW(part, path, MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(part);
    return false;
}

// DirectWrite loads fonts by path only, so the embedded ones are kept in the user's app data.
int32_t clickity_font(uint32_t index, char *spec, size_t cap) {
    const Font *font = embedded_font(index);
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", dir, MAX_PATH - 64);
    if (!font || !len || len >= MAX_PATH - 64) return 0;
    wcscat(dir, L"\\clickity");
    CreateDirectoryW(dir, NULL);
    wcscat(dir, L"\\fonts");
    CreateDirectoryW(dir, NULL);
    if (swprintf(path, MAX_PATH, L"%ls\\%hs.ttf", dir, font->name) < 0 || !store(path, font)) return 0;
    int written = WideCharToMultiByte(CP_UTF8, 0, path, -1, spec, (int)cap, NULL, NULL);
    return written > 1 ? written - 1 : 0;
}
