// Copyright (C) 2026 Shawn Clarady
// SPDX-License-Identifier: GPL-3.0-only
// Distributed without warranty; see LICENSE for details.
//
// Two layers, because each one alone has a gap:
//
// 1. Keyboard and mouse hooks. Windows shows every key press and mouse event
//    to these first, and they swallow it. They do not see touch or pen, and
//    Windows does not call them while a program run as administrator is in
//    front.
// 2. An all but invisible window over every monitor that also takes the
//    keyboard focus. It catches touch and pen, and because it is in front, a
//    program run as administrator never is.
//
// Windows removes both by itself if this program ends, even after a crash, so
// a bug can never leave the computer locked for good.
#include "lock.h"
#include "core.h"
#include <initguid.h>
#include <propsys.h>
#include <propkeydef.h>
#include <shellapi.h>

namespace lock {
namespace {

enum { MSG_PIN = WM_APP + 1, TIMER_GUARD = 1 };
DEFINE_PROPERTYKEY(KEY_NoEdgeGesture, 0x32CE38B2, 0x2C9A, 0x41B1, 0x9B, 0xC5, 0xB3, 0x78, 0x43, 0x94, 0xAA, 0x44, 2);

SRWLOCK guard = SRWLOCK_INIT;   // protects the next four
core::PinBuffer pin;
bool is_down[2][256];           // number pad keys now down, to ignore auto-repeat
bool finished;                  // right PIN given; swallow what is left
bool enter_down;

bool held[256];                 // keys already down when the lock began
int held_buttons;               // same for mouse buttons
bool busy;
HWND cover;
bool (*pin_check)(const std::string &);
bool awake;
Result result;
bool done;

// Both layers send keys here. They never both see the same key press.
void on_key(unsigned scan, bool extended, bool up) {
    int k = core::numpad_key(scan & 0xFF, extended);
    if (k == core::KEY_NONE) return;
    AcquireSRWLockExclusive(&guard);
    bool &down = is_down[extended][scan & 0xFF];
    bool repeat = down;
    down = !up;
    if (k == core::KEY_ENTER) enter_down = !up;
    if (!up && !repeat && !finished) {
        if (k == core::KEY_ENTER) {
            std::string d = pin.submit();
            // Checking a PIN is slow on purpose, and a slow hook gets removed
            // by Windows, so the window does the checking.
            WPARAM packed = d.size();
            for (char c : d) packed = packed << 4 | WPARAM(c - '0');
            if (d.size() == 4) PostMessageW(cover, MSG_PIN, packed & 0xFFFF, 0);
        } else {
            pin.key(k);
        }
    }
    ReleaseSRWLockExclusive(&guard);
}

LRESULT CALLBACK key_hook(int code, WPARAM w, LPARAM l) {
    if (code != HC_ACTION) return CallNextHookEx(nullptr, code, w, l);
    auto *k = reinterpret_cast<KBDLLHOOKSTRUCT *>(l);
    bool up = k->flags & LLKHF_UP;
    on_key(k->scanCode, k->flags & LLKHF_EXTENDED, up);
    // A key that was down before the lock must be seen going up again, or
    // Windows would think it is still held after unlocking.
    if (up && k->vkCode < 256 && held[k->vkCode]) {
        held[k->vkCode] = false;
        return CallNextHookEx(nullptr, code, w, l);
    }
    return 1;
}

LRESULT CALLBACK mouse_hook(int code, WPARAM w, LPARAM l) {
    if (code != HC_ACTION) return CallNextHookEx(nullptr, code, w, l);
    bool up = w == WM_LBUTTONUP || w == WM_RBUTTONUP || w == WM_MBUTTONUP || w == WM_XBUTTONUP;
    if (up && held_buttons > 0) {
        --held_buttons;
        return CallNextHookEx(nullptr, code, w, l);
    }
    return 1;
}

struct HookStart { HANDLE ready; bool ok; };

// The hooks get a thread of their own that never does anything else, so they
// always answer in time.
DWORD WINAPI hook_thread(void *arg) {
    auto *start = static_cast<HookStart *>(arg);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    HINSTANCE me = GetModuleHandleW(nullptr);
    MSG m;
    PeekMessageW(&m, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // make the message queue
    HHOOK keys = SetWindowsHookExW(WH_KEYBOARD_LL, key_hook, me, 0);
    HHOOK mouse = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook, me, 0);
    start->ok = keys && mouse;
    bool ok = start->ok;
    SetEvent(start->ready);  // start is gone after this
    if (ok) {
        SetTimer(nullptr, 0, 5000, nullptr);
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {
            if (m.message != WM_TIMER) continue;
            // Windows drops a hook without a word if the computer was too busy
            // to answer in time (after sleep, for example). Put in fresh ones.
            if (HHOOK h = SetWindowsHookExW(WH_KEYBOARD_LL, key_hook, me, 0)) {
                UnhookWindowsHookEx(keys);
                keys = h;
            }
            if (HHOOK h = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook, me, 0)) {
                UnhookWindowsHookEx(mouse);
                mouse = h;
            }
        }
    }
    if (keys) UnhookWindowsHookEx(keys);
    if (mouse) UnhookWindowsHookEx(mouse);
    return 0;
}

RECT all_monitors() {
    RECT r;
    r.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    r.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    r.right = r.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    r.bottom = r.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return r;
}

void stay_in_front(HWND w) {
    RECT r = all_monitors();
    SetWindowPos(w, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
    HWND front = GetForegroundWindow();
    if (front == w) return;
    if (!SetForegroundWindow(w) || GetForegroundWindow() != w) {
        // Windows may refuse unless we share input with the window in front.
        DWORD other = front ? GetWindowThreadProcessId(front, nullptr) : 0, me = GetCurrentThreadId();
        if (other && other != me && AttachThreadInput(me, other, TRUE)) {
            SetForegroundWindow(w);
            AttachThreadInput(me, other, FALSE);
        }
    }
    SetFocus(w);
}

LRESULT CALLBACK cover_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case MSG_PIN: {
        std::string d(4, '0');
        for (int i = 0; i < 4; ++i) d[i] = char('0' + (wp >> (4 * (3 - i)) & 0xF));
        if (!done && pin_check(d)) {
            AcquireSRWLockExclusive(&guard);
            finished = true;
            ReleaseSRWLockExclusive(&guard);
            result = UNLOCKED;
            done = true;
        }
        return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP:
        on_key(lp >> 16 & 0xFF, lp >> 24 & 1, msg == WM_KEYUP || msg == WM_SYSKEYUP);
        return 0;
    case WM_TIMER: case WM_DISPLAYCHANGE:
        if (!done) stay_in_front(w);
        return 0;
    case WM_SYSCOMMAND:
        if (((wp & 0xFFF0) == SC_SCREENSAVE || (wp & 0xFFF0) == SC_MONITORPOWER) && !awake) break;
        return 0;
    case WM_CLOSE:
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_ACTIVATEANDEAT;
    case WM_CHAR: case WM_SYSCHAR: case WM_CONTEXTMENU: case WM_TOUCH: case WM_GESTURE:
    case 0x0245: case 0x0246: case 0x0247: case 0x024E: case 0x024F:  // WM_POINTER...
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
        return TRUE;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND make_cover() {
    HINSTANCE me = GetModuleHandleW(nullptr);
    static ATOM made = [&] {
        WNDCLASSW c = {};
        c.lpfnWndProc = cover_proc;
        c.hInstance = me;
        c.lpszClassName = L"ClearLockCover";
        c.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        return RegisterClassW(&c);
    }();
    (void)made;
    RECT r = all_monitors();
    HWND w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ClearLockCover", L"ClearLock",
                             WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, me, nullptr);
    if (!w) return nullptr;
    // 1 of 255: cannot be seen, but still catches touch. 0 would let it through.
    SetLayeredWindowAttributes(w, 0, 1, LWA_ALPHA);
    // Do not hide the taskbar as if this were a full-screen video.
    SetPropW(w, L"NonRudeHWND", reinterpret_cast<HANDLE>(TRUE));
    // Turn off swiping in from the edge of a touchscreen.
    IPropertyStore *store = nullptr;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(w, IID_PPV_ARGS(&store))) && store) {
        PROPVARIANT v = {};
        v.vt = VT_BOOL;
        v.boolVal = VARIANT_TRUE;
        store->SetValue(KEY_NoEdgeGesture, v);
        store->Release();
    }
    return w;
}

void pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) {  // hand it on to the main loop
            PostQuitMessage(int(m.wParam));
            done = true;
            return;
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

bool anything_held() {
    for (int vk = 1; vk < 256; ++vk)
        if (GetAsyncKeyState(vk) & 0x8000) return true;
    return false;
}

}  // namespace

bool active() { return busy; }

Result run(bool (*check)(const std::string &), int timeout, bool keep_screen_on) {
    if (busy) return BUSY;
    busy = true;
    // The shortcut keys, or the mouse button that clicked the icon, are often
    // still down. Let them go up first.
    done = false;
    for (ULONGLONG end = GetTickCount64() + 2000; anything_held() && GetTickCount64() < end && !done;) {
        pump();
        Sleep(15);
    }
    pin_check = check;
    awake = keep_screen_on;
    result = FAILED;
    pin = core::PinBuffer();
    ZeroMemory(is_down, sizeof is_down);
    finished = enter_down = false;
    held_buttons = 0;
    for (int vk = 1; vk < 256; ++vk) {
        held[vk] = GetAsyncKeyState(vk) & 0x8000;
        if (held[vk] && (vk <= 2 || (vk >= 4 && vk <= 6))) ++held_buttons;
    }

    HWND before = GetForegroundWindow();
    cover = done ? nullptr : make_cover();
    HANDLE thread = nullptr;
    DWORD id = 0;
    if (cover) {
        HookStart start = {CreateEventW(nullptr, TRUE, FALSE, nullptr), false};
        thread = CreateThread(nullptr, 0, hook_thread, &start, 0, &id);
        if (thread) WaitForSingleObject(start.ready, INFINITE);
        CloseHandle(start.ready);
        // All or nothing: half a lock would be confusing and unsafe.
        if (thread && start.ok) {
            ShowWindow(cover, SW_SHOWNA);
            stay_in_front(cover);
            SetTimer(cover, TIMER_GUARD, 500, nullptr);
            if (awake) SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
            ULONGLONG end = timeout ? GetTickCount64() + timeout * 1000ULL : 0;
            while (!done) {
                pump();
                if (done) break;
                DWORD wait = INFINITE;
                if (end) {
                    ULONGLONG now = GetTickCount64();
                    if (now >= end) { result = TIMED_OUT; break; }
                    wait = DWORD(end - now);
                }
                MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
            // Keep swallowing until Enter is let go, so that the program you go
            // back to does not get an Enter it never asked for.
            for (ULONGLONG stop = GetTickCount64() + 1500; GetTickCount64() < stop;) {
                AcquireSRWLockShared(&guard);
                bool wait = enter_down;
                ReleaseSRWLockShared(&guard);
                if (!wait) break;
                pump();
                Sleep(10);
            }
            SetThreadExecutionState(ES_CONTINUOUS);
        }
    }
    if (thread) {
        PostThreadMessageW(id, WM_QUIT, 0, 0);
        WaitForSingleObject(thread, 3000);
        CloseHandle(thread);
    }
    if (cover) {
        KillTimer(cover, TIMER_GUARD);
        if (before && before != cover && IsWindow(before)) SetForegroundWindow(before);
        RemovePropW(cover, L"NonRudeHWND");
        DestroyWindow(cover);
        cover = nullptr;
    }
    pin = core::PinBuffer();
    busy = false;
    return result;
}

}  // namespace lock
