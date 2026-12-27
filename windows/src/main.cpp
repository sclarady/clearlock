// Copyright (C) 2026 Shawn Clarady
// SPDX-License-Identifier: GPL-3.0-only
// Distributed without warranty; see LICENSE for details.
//
// ClearLock for Windows: the notification area icon, the PIN and Settings
// windows, the keyboard shortcut and the check for new versions.
#include "core.h"
#include "lock.h"
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <objidl.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <string>
#include <vector>

#define VERSION "1.7"
#define WVERSION L"1.7"
using std::wstring;

namespace {

const wchar_t *KEY = L"Software\\ClearLock";
const wchar_t *RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t *TRAY_CLASS = L"ClearLockTray";
const wchar_t *RELEASES = L"https://github.com/sclarady/clearlock/releases";
const DWORD ROUNDS = 200000;

enum { MSG_COMMAND = WM_APP + 10, MSG_TRAY, MSG_UPDATE };
enum { CMD_LOCK = 1, CMD_TEST, CMD_SETTINGS, CMD_PIN, CMD_QUIT, CMD_TIMEOUT, CMD_HIDDEN };
enum { HOTKEY_ID = 1, TRAY_ID = 1 };

HINSTANCE app;
HWND tray, settings;
HICON big_icon, small_icon;
Gdiplus::Image *logo;
bool in_dialog;       // the PIN window or a question is open
bool checking;        // an update check is running
bool shortcut_works;
wstring balloon_link;

// ---------------------------------------------------------------- settings

DWORD get_number(const wchar_t *name, DWORD fallback) {
    DWORD v = 0, size = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, KEY, name, RRF_RT_REG_DWORD, nullptr, &v, &size) ? fallback : v;
}

bool put(const wchar_t *name, DWORD type, const void *data, DWORD size) {
    return !RegSetKeyValueW(HKEY_CURRENT_USER, KEY, name, type, data, size);
}

bool put_number(const wchar_t *name, DWORD v) { return put(name, REG_DWORD, &v, sizeof v); }

std::string get_text(const wchar_t *name) {
    wchar_t buf[100] = L"";
    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY, name, RRF_RT_REG_SZ, nullptr, buf, &size)) return "";
    std::string s;
    for (wchar_t *c = buf; *c; ++c) s += char(*c);
    return s;
}

wstring wide(const std::string &s) { return wstring(s.begin(), s.end()); }

void put_text(const wchar_t *name, const std::string &s) {
    wstring w = wide(s);
    put(name, REG_SZ, w.c_str(), DWORD((w.size() + 1) * sizeof(wchar_t)));
}

ULONGLONG get_time(const wchar_t *name) {
    ULONGLONG v = 0;
    DWORD size = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, KEY, name, RRF_RT_REG_QWORD, nullptr, &v, &size) ? 0 : v;
}

ULONGLONG now_seconds() {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (ULONGLONG(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 10000000;
}

wstring my_path() {
    wchar_t p[2048] = L"";
    GetModuleFileNameW(nullptr, p, 2047);
    return p;
}

bool starts_with_windows() {
    return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"ClearLock", RRF_RT_REG_SZ, nullptr, nullptr, nullptr);
}

bool start_with_windows(bool on) {
    if (!on) {
        LONG e = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"ClearLock");
        return !e || e == ERROR_FILE_NOT_FOUND;
    }
    wstring v = L"\"" + my_path() + L"\" --tray";
    return !RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"ClearLock", REG_SZ, v.c_str(), DWORD((v.size() + 1) * sizeof(wchar_t)));
}

// --------------------------------------------------------------------- PIN

bool pin_hash(const std::string &pin, const BYTE *salt, BYTE *out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG)) return false;
    NTSTATUS s = BCryptDeriveKeyPBKDF2(alg, PUCHAR(pin.data()), ULONG(pin.size()), PUCHAR(salt), 16, ROUNDS, out, 32, 0);
    BCryptCloseAlgorithmProvider(alg, 0);
    return s == 0;
}

bool load_pin(BYTE *salt, BYTE *hash) {
    BYTE both[48];
    DWORD size = sizeof both;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY, L"Pin", RRF_RT_REG_BINARY, nullptr, both, &size) || size != 48) return false;
    memcpy(salt, both, 16);
    memcpy(hash, both + 16, 32);
    return true;
}

bool pin_set() { BYTE s[16], h[32]; return load_pin(s, h); }

bool check_pin(const std::string &pin) {
    BYTE salt[16], want[32], got[32];
    if (!load_pin(salt, want) || !pin_hash(pin, salt, got)) return false;
    BYTE diff = 0;
    for (int i = 0; i < 32; ++i) diff |= want[i] ^ got[i];
    return diff == 0;
}

bool save_pin(const std::string &pin) {
    BYTE both[48];
    if (BCryptGenRandom(nullptr, both, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG) || !pin_hash(pin, both, both + 16)) return false;
    return put(L"Pin", REG_BINARY, both, sizeof both);
}

// ---------------------------------------------------------- shared by windows

const COLORREF NAVY = RGB(5, 32, 78), BLUE = RGB(12, 98, 182), CYAN = RGB(64, 190, 255);
const COLORREF INK = RGB(28, 32, 40), GREY = RGB(92, 100, 114), RED = RGB(178, 34, 34);
const int HEADER = 88;
int dpi = 96;
HFONT font, bold_font, title_font, digit_font;

int S(int v) { return MulDiv(v, dpi, 96); }

HFONT make_font(int points10, int weight, const wchar_t *face = L"Segoe UI") {
    return CreateFontW(-MulDiv(points10, dpi, 720), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

void open_link(const wstring &url) { ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void put_text_at(HDC dc, const wstring &s, HFONT f, COLORREF color, RECT r, UINT how) {
    HGDIOBJ old = SelectObject(dc, f);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s.c_str(), -1, &r, how | DT_NOPREFIX);
    SelectObject(dc, old);
}

void paint_header(HDC dc, int width) {
    TRIVERTEX v[2] = {{0, 0, COLOR16(GetRValue(NAVY) << 8), COLOR16(GetGValue(NAVY) << 8), COLOR16(GetBValue(NAVY) << 8), 0},
                      {width, S(HEADER), COLOR16(GetRValue(BLUE) << 8), COLOR16(GetGValue(BLUE) << 8), COLOR16(GetBValue(BLUE) << 8), 0}};
    GRADIENT_RECT g = {0, 1};
    GradientFill(dc, v, 2, &g, 1, GRADIENT_FILL_RECT_H);
    RECT line = {0, S(HEADER) - S(3), width, S(HEADER)};
    HBRUSH b = CreateSolidBrush(CYAN);
    FillRect(dc, &line, b);
    DeleteObject(b);
    if (logo) {
        Gdiplus::Graphics gr(dc);
        gr.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        gr.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        gr.DrawImage(logo, S(18), S(11), S(62), S(62));
    }
    put_text_at(dc, L"ClearLock", title_font, RGB(255, 255, 255), {S(94), S(14), width, S(50)}, DT_SINGLELINE | DT_VCENTER);
    put_text_at(dc, L"Lock your input. Not your view.", font, RGB(200, 226, 250), {S(95), S(50), width, S(72)}, DT_SINGLELINE | DT_VCENTER);
}

// Our windows let Windows scale them between monitors; the lock does its own.
struct SystemDpi {
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    ~SystemDpi() { SetThreadDpiAwarenessContext(old); }
};

HWND make_window(const wchar_t *cls, WNDPROC proc, const wchar_t *title, int w, int h, HWND owner) {
    WNDCLASSW c = {};
    c.lpfnWndProc = proc;
    c.hInstance = app;
    c.lpszClassName = cls;
    c.hIcon = big_icon;
    c.hCursor = LoadCursor(nullptr, IDC_ARROW);
    c.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    RegisterClassW(&c);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    if (owner) style &= ~WS_MINIMIZEBOX;
    RECT r = {0, 0, S(w), S(h)};
    AdjustWindowRect(&r, style, FALSE);
    int W = r.right - r.left, H = r.bottom - r.top;
    RECT area = {0, 0, 1024, 768};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    int x = area.left + (area.right - area.left - W) / 2, y = max<int>(area.top, area.top + (area.bottom - area.top - H) / 2);
    HWND win = CreateWindowExW(0, cls, title, style, x, y, W, H, owner, nullptr, app, nullptr);
    SendMessageW(win, WM_SETICON, ICON_SMALL, LPARAM(small_icon));
    return win;
}

// A question with large, clearly worded buttons. Returns the button number
// (100, 101, ...) or 0 when closed.
int ask(HWND owner, const wstring &heading, const wstring &words, const std::vector<wstring> &choices, PCWSTR icon = nullptr) {
    std::vector<TASKDIALOG_BUTTON> b;
    for (size_t i = 0; i < choices.size(); ++i) b.push_back({int(100 + i), choices[i].c_str()});
    TASKDIALOGCONFIG c = {};
    c.cbSize = sizeof c;
    c.hwndParent = owner;
    c.hInstance = app;
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | (choices.size() > 1 ? TDF_USE_COMMAND_LINKS : 0) | (icon ? 0 : TDF_USE_HICON_MAIN);
    c.pszWindowTitle = L"ClearLock";
    if (icon) c.pszMainIcon = icon; else c.hMainIcon = big_icon;
    c.pszMainInstruction = heading.c_str();
    c.pszContent = words.c_str();
    c.cButtons = UINT(b.size());
    c.pButtons = b.data();
    c.nDefaultButton = 100;
    int pressed = 0;
    bool was = in_dialog;
    in_dialog = true;
    if (!owner) SetForegroundWindow(tray);
    if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr))) pressed = 0;
    in_dialog = was;
    return pressed >= 100 ? pressed : 0;
}

void say(HWND owner, const wstring &heading, const wstring &words, PCWSTR icon = nullptr) { ask(owner, heading, words, {L"OK"}, icon); }

// -------------------------------------------------------------- PIN window
//
// The PIN has to be typed on the number pad here too. That proves the computer
// has one and that it works, before anything is ever locked.

struct PinWindow {
    bool confirming, saved, closed, warn;
    core::PinBuffer typed;
    std::string first;
    wstring note;
} pw;

void pin_note(HWND w, const wchar_t *text, bool warn) {
    pw.note = text;
    pw.warn = warn;
    InvalidateRect(w, nullptr, FALSE);
}

void pin_key(HWND w, LPARAM lp, WPARAM vk) {
    int k = core::numpad_key(lp >> 16 & 0xFF, lp >> 24 & 1);
    if (vk == VK_ESCAPE) { DestroyWindow(w); return; }
    if (k == core::KEY_NONE) {
        if ((vk >= '0' && vk <= '9') || vk == VK_RETURN)
            pin_note(w, L"That key is not on the number pad. Use the number pad at the right end of the keyboard: "
                        L"ClearLock only unlocks from there.", true);
        return;
    }
    if (k != core::KEY_ENTER) {
        // Here a fifth digit is a mistake, not a fresh start.
        if (k == core::KEY_DELETE || pw.typed.digits.size() < 4) pw.typed.key(k);
        pin_note(w, pw.typed.digits.size() == 4 ? L"Now press Enter on the number pad." : L"", false);
        return;
    }
    if (pw.typed.digits.size() < 4) {
        pin_note(w, L"The PIN needs four digits.", true);
        return;
    }
    std::string pin = pw.typed.submit();
    if (!pw.confirming) {
        pw.first = pin;
        pw.confirming = true;
        pin_note(w, L"", false);
    } else if (pin != pw.first) {
        pw.confirming = false;
        pin_note(w, L"The two PINs were not the same. Choose your PIN again.", true);
    } else if (!save_pin(pin)) {
        pin_note(w, L"Windows could not save the PIN. Please try again.", true);
    } else {
        // Close when Enter goes up (see pin_proc). A key held a little long
        // would otherwise answer the next question too.
        pw.saved = true;
        pin_note(w, L"PIN saved.", false);
    }
}

void paint_pin(HWND w, HDC dc) {
    RECT all;
    GetClientRect(w, &all);
    FillRect(dc, &all, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    paint_header(dc, all.right);
    put_text_at(dc, pw.confirming ? L"Type the same PIN again" : L"Choose a four-digit PIN", bold_font, INK,
                {0, S(108), all.right, S(134)}, DT_CENTER | DT_SINGLELINE);
    put_text_at(dc, L"Use the number pad, then press the number pad\u2019s Enter key.", font, GREY,
                {0, S(136), all.right, S(158)}, DT_CENTER | DT_SINGLELINE);
    int size = S(54), gap = S(14), x = (all.right - 4 * size - 3 * gap) / 2, y = S(176);
    for (int i = 0; i < 4; ++i, x += size + gap) {
        bool full = i < int(pw.typed.digits.size()), next = i == int(pw.typed.digits.size());
        HPEN pen = CreatePen(PS_SOLID, S(next ? 3 : 1), next ? BLUE : full ? BLUE : RGB(170, 180, 195));
        HBRUSH fill = CreateSolidBrush(full ? RGB(232, 244, 255) : RGB(255, 255, 255));
        HGDIOBJ p = SelectObject(dc, pen), b = SelectObject(dc, fill);
        RoundRect(dc, x, y, x + size, y + size, S(12), S(12));
        SelectObject(dc, p);
        SelectObject(dc, b);
        DeleteObject(pen);
        DeleteObject(fill);
        if (full) put_text_at(dc, L"\u25CF", digit_font, NAVY, {x, y, x + size, y + size}, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    wstring note = pw.note.empty() ? L"The number pad\u2019s decimal key removes the last digit." : pw.note;
    put_text_at(dc, note, font, pw.warn ? RED : GREY, {S(30), S(248), all.right - S(30), S(300)}, DT_CENTER | DT_WORDBREAK);
}

LRESULT CALLBACK pin_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_KEYDOWN:
        if (!(lp & 1 << 30) && !pw.saved) pin_key(w, lp, wp);  // ignore auto-repeat
        return 0;
    case WM_KEYUP:
        if (pw.saved) DestroyWindow(w);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT r;
        GetClientRect(w, &r);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paint_pin(w, mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_DESTROY: pw.closed = true; return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND pin_window;

bool choose_pin(HWND owner) {
    if (pin_window) { SetForegroundWindow(pin_window); return false; }
    SystemDpi d;
    pw = PinWindow();
    bool was = in_dialog;
    in_dialog = true;
    pin_window = make_window(L"ClearLockPin", pin_proc, L"ClearLock PIN", 480, 312, owner);
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(pin_window, SW_SHOW);
    SetForegroundWindow(pin_window);
    MSG m;
    while (!pw.closed && GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (!pw.closed) { PostQuitMessage(0); DestroyWindow(pin_window); }
    pin_window = nullptr;
    if (owner) { EnableWindow(owner, TRUE); SetForegroundWindow(owner); }
    in_dialog = was;
    bool saved = pw.saved;
    pw = PinWindow();
    return saved;
}

// ------------------------------------------------------- keyboard shortcut

struct Combo { UINT mods, key; };

wstring label(Combo c) {
    wstring s;
    if (c.mods & MOD_WIN) s += L"Windows key + ";
    if (c.mods & MOD_CONTROL) s += L"Ctrl + ";
    if (c.mods & MOD_ALT) s += L"Alt + ";
    if (c.mods & MOD_SHIFT) s += L"Shift + ";
    return s + (c.key >= VK_F1 && c.key <= VK_F12 ? L"F" + std::to_wstring(c.key - VK_F1 + 1) : wstring(1, wchar_t(c.key)));
}

// On many keyboards the AltGr key counts as Ctrl + Alt and types extra
// letters. Locking whenever someone types one of those would be awful.
bool types_a_letter(Combo c) {
    if ((c.mods & (MOD_CONTROL | MOD_ALT)) != (MOD_CONTROL | MOD_ALT) || (c.mods & MOD_WIN)) return false;
    HKL layouts[32];
    int n = GetKeyboardLayoutList(32, layouts);
    for (int i = 0; i < n; ++i) {
        BYTE keys[256] = {};
        keys[VK_CONTROL] = keys[VK_LCONTROL] = keys[VK_MENU] = keys[VK_RMENU] = 0x80;
        if (c.mods & MOD_SHIFT) keys[VK_SHIFT] = 0x80;
        wchar_t out[8];
        int got = ToUnicodeEx(c.key, MapVirtualKeyExW(c.key, MAPVK_VK_TO_VSC, layouts[i]), keys, out, 8, 4, layouts[i]);
        if (got < 0 || (got > 0 && out[0] >= 32)) return true;
    }
    return false;
}

wstring problem(Combo c) {
    bool win = c.mods & MOD_WIN, ctrl_alt = (c.mods & (MOD_CONTROL | MOD_ALT)) == (MOD_CONTROL | MOD_ALT);
    if (!ctrl_alt && !(win && (c.mods & ~MOD_WIN))) return L"Tick Ctrl plus Alt, or the Windows key plus one more.";
    if (win && c.key == 'L') return L"Windows keeps the Windows key with L for its own lock screen. Please pick another.";
    if (types_a_letter(c)) return L"Those keys type a letter on your keyboard. Please pick another.";
    return L"";
}

Combo saved_combo() { return {get_number(L"ShortcutMods", 0), get_number(L"ShortcutKey", 0)}; }
Combo suggestion() {
    Combo c = {MOD_CONTROL | MOD_ALT, 'L'};
    return types_a_letter(c) ? Combo{MOD_CONTROL | MOD_ALT, VK_F9} : c;
}

void update_tray_tip();

bool register_saved() {
    UnregisterHotKey(tray, HOTKEY_ID);
    Combo c = saved_combo();
    shortcut_works = c.key && RegisterHotKey(tray, HOTKEY_ID, c.mods | MOD_NOREPEAT, c.key);
    update_tray_tip();
    return shortcut_works || !c.key;
}

// false: another program already uses these keys; the old shortcut stays.
bool use_combo(Combo c) {
    UnregisterHotKey(tray, HOTKEY_ID);
    if (!RegisterHotKey(tray, HOTKEY_ID, c.mods | MOD_NOREPEAT, c.key)) { register_saved(); return false; }
    put_number(L"ShortcutMods", c.mods);
    put_number(L"ShortcutKey", c.key);
    put_number(L"ShortcutAsked", 1);
    start_with_windows(true);  // the shortcut only works while we run
    return register_saved();
}

void remove_combo() {
    put_number(L"ShortcutMods", 0);
    put_number(L"ShortcutKey", 0);
    register_saved();
}

// ---------------------------------------------------- notification area icon

NOTIFYICONDATAW tray_data(UINT flags) {
    NOTIFYICONDATAW n = {};
    n.cbSize = sizeof n;
    n.hWnd = tray;
    n.uID = TRAY_ID;
    n.uFlags = flags;
    n.uCallbackMessage = MSG_TRAY;
    n.hIcon = small_icon;
    wstring tip = L"ClearLock";
    if (shortcut_works) tip += L"\nPress " + label(saved_combo()) + L" to lock";
    lstrcpynW(n.szTip, tip.c_str(), ARRAYSIZE(n.szTip));
    return n;
}

void add_tray() {
    NOTIFYICONDATAW n = tray_data(NIF_ICON | NIF_MESSAGE | NIF_TIP);
    Shell_NotifyIconW(NIM_ADD, &n);
}

void update_tray_tip() {
    NOTIFYICONDATAW n = tray_data(NIF_TIP);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

bool notice(const wstring &title, const wstring &words, const wstring &link = L"") {
    NOTIFYICONDATAW n = tray_data(NIF_INFO);
    lstrcpynW(n.szInfoTitle, title.c_str(), ARRAYSIZE(n.szInfoTitle));
    lstrcpynW(n.szInfo, words.c_str(), ARRAYSIZE(n.szInfo));
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    n.hBalloonIcon = big_icon;
    balloon_link = link;
    return Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ------------------------------------------------------------ new versions
//
// At most once a day, after unlocking. Reads the list of releases, sends
// nothing about the user, and never downloads or installs anything.

struct Answer { bool worked, asked; core::Release release; };

bool fetch_releases(std::string &body) {
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"ClearLock", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = s ? WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/sclarady/clearlock/releases?per_page=50", nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (s) WinHttpSetTimeouts(s, 15000, 15000, 15000, 15000);
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json", DWORD(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        if (status == 200) {
            char buf[8192];
            DWORD got = 0;
            while ((ok = WinHttpReadData(r, buf, sizeof buf, &got)) && got && body.size() < 4 * 1024 * 1024) body.append(buf, got);
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

DWORD WINAPI check_thread(void *asked) {
    std::string body;
    auto *a = new Answer{fetch_releases(body), asked != nullptr, {}};
    if (a->worked) a->release = core::find_release(body);
    if (!PostMessageW(tray, MSG_UPDATE, 0, LPARAM(a))) delete a;
    return 0;
}

// A newer version found earlier, without going online.
std::string known_version() {
    std::string v = get_text(L"LatestVersion");
    return core::valid_version(v) && core::newer(v, VERSION) ? v : "";
}

wstring version_page() {
    std::string tag = get_text(L"LatestTag");
    return tag.empty() ? RELEASES : RELEASES + wstring(L"/tag/") + wide(tag);
}

bool start_check(bool asked) {
    if (checking) return true;
    HANDLE t = CreateThread(nullptr, 0, check_thread, asked ? &checking : nullptr, 0, nullptr);
    checking = t != nullptr;
    if (t) CloseHandle(t);
    return checking;
}

void tell_about_update() {
    std::string v = known_version();
    if (v.empty() || get_text(L"ToldVersion") == v) return;
    if (notice(L"ClearLock " + wide(v) + L" is available",
               L"You have " WVERSION L". Click here to see the download. You can turn these notices off in ClearLock Settings.", version_page()))
        put_text(L"ToldVersion", v);
}

void after_unlock() {
    if (!get_number(L"CheckUpdates", 1)) return;
    ULONGLONG now = now_seconds(), next = get_time(L"NextCheck"), set = get_time(L"CheckSet");
    // now < set: the clock was set back, which must not stop the checks.
    if (now >= next || now < set) start_check(false);
    else tell_about_update();
}

// --------------------------------------------------------- Settings window

enum { ID_PIN = 200, ID_TEST, ID_CTRL, ID_ALT, ID_SHIFT, ID_WIN, ID_KEY, ID_SAVE, ID_REMOVE, ID_AWAKE, ID_START, ID_UPDATES,
       ID_DOWNLOAD, ID_CHECK, ID_LOCK, ID_NOTE, ID_NOW, ID_PINTEXT, ID_STATUS };
const int WIDTH = 610, HEIGHT = 650;
const int LINES[] = {172, 304, 398, 474, 588};
bool note_warn;

HWND item(int id) { return GetDlgItem(settings, id); }
void set_item(int id, const wstring &s) { SetWindowTextW(item(id), s.c_str()); InvalidateRect(item(id), nullptr, TRUE); }
bool ticked(int id) { return SendMessageW(item(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }
void tick(int id, bool on) { SendMessageW(item(id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

Combo picked() {
    Combo c = {0, 0};
    if (ticked(ID_CTRL)) c.mods |= MOD_CONTROL;
    if (ticked(ID_ALT)) c.mods |= MOD_ALT;
    if (ticked(ID_SHIFT)) c.mods |= MOD_SHIFT;
    if (ticked(ID_WIN)) c.mods |= MOD_WIN;
    int i = int(SendMessageW(item(ID_KEY), CB_GETCURSEL, 0, 0));
    c.key = i < 26 ? 'A' + i : VK_F1 + i - 26;
    return c;
}

void shortcut_note(const wstring &s, bool warn) { note_warn = warn; set_item(ID_NOTE, s); }

void refresh_shortcut() {
    Combo c = saved_combo();
    set_item(ID_NOW, !c.key ? L"Current shortcut: none" : L"Current shortcut: " + label(c) +
             (shortcut_works ? L"" : L" (not working: another program uses it)"));
    EnableWindow(item(ID_REMOVE), c.key != 0);
}

void picked_changed() {
    wstring p = problem(picked());
    EnableWindow(item(ID_SAVE), p.empty());
    shortcut_note(p.empty() ? L"New shortcut: " + label(picked()) : p, !p.empty());
}

void refresh_pin() {
    bool set = pin_set();
    set_item(ID_PINTEXT, set ? L"Your PIN is set. Unlock by typing it on the number pad, then the number pad\u2019s Enter."
                             : L"No PIN yet. ClearLock needs one before it can lock.");
    set_item(ID_PIN, set ? L"Change PIN\u2026" : L"Set PIN\u2026");
    EnableWindow(item(ID_TEST), set);
    EnableWindow(item(ID_LOCK), set);
}

void refresh_updates(const wchar_t *extra = L"") {
    std::string v = known_version();
    ShowWindow(item(ID_DOWNLOAD), v.empty() ? SW_HIDE : SW_SHOW);
    set_item(ID_STATUS, v.empty() ? wstring(L"You have ClearLock " WVERSION L".") + extra
                                  : L"ClearLock " + wide(v) + L" is available. You have " WVERSION L".");
}

void lock_now(int timeout, bool test);

LRESULT CALLBACK settings_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT r;
        GetClientRect(w, &r);
        paint_header(dc, r.right);
        HBRUSH b = CreateSolidBrush(RGB(222, 227, 235));
        for (int y : LINES) { RECT l = {S(20), S(y), r.right - S(20), S(y) + 1}; FillRect(dc, &l, b); }
        DeleteObject(b);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: {
        int id = GetDlgCtrlID(HWND(lp));
        SetTextColor(HDC(wp), id == ID_NOTE && note_warn ? RED : id == ID_NOTE || id == 0 ? GREY : INK);
        SetBkColor(HDC(wp), RGB(255, 255, 255));
        return LRESULT(GetStockObject(WHITE_BRUSH));
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        switch (id) {
        case ID_PIN: choose_pin(w); refresh_pin(); return 0;
        case ID_TEST: PostMessageW(tray, MSG_COMMAND, CMD_TEST, 60); return 0;
        case ID_LOCK: PostMessageW(tray, MSG_COMMAND, CMD_LOCK, 0); return 0;
        case ID_KEY: if (HIWORD(wp) == CBN_SELCHANGE) picked_changed(); return 0;
        case ID_CTRL: case ID_ALT: case ID_SHIFT: case ID_WIN: picked_changed(); return 0;
        case ID_SAVE: {
            Combo c = picked();
            if (!problem(c).empty()) return 0;
            if (use_combo(c)) shortcut_note(L"Saved. The shortcut only locks: unlock with your PIN.", false);
            else shortcut_note(label(c) + L" is already used by another program. Please pick another.", true);
            tick(ID_START, starts_with_windows());
            refresh_shortcut();
            return 0;
        }
        case ID_REMOVE:
            remove_combo();
            refresh_shortcut();
            shortcut_note(L"Shortcut removed. You can still start ClearLock from its icon.", false);
            SetFocus(item(ID_CTRL));
            return 0;
        case ID_AWAKE: put_number(L"KeepScreenOn", ticked(ID_AWAKE)); return 0;
        case ID_START:
            if (!start_with_windows(ticked(ID_START))) tick(ID_START, starts_with_windows());
            return 0;
        case ID_UPDATES: put_number(L"CheckUpdates", ticked(ID_UPDATES)); return 0;
        case ID_DOWNLOAD: open_link(version_page()); return 0;
        case ID_CHECK:
            if (start_check(true)) {
                EnableWindow(item(ID_CHECK), FALSE);
                set_item(ID_STATUS, L"Checking\u2026");
            }
            return 0;
        case IDCANCEL: DestroyWindow(w); return 0;
        }
        break;
    }
    case WM_DESTROY: settings = nullptr; return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND control(const wchar_t *cls, const wchar_t *text, DWORD style, int id, int x, int y, int w, int h, HFONT f = font) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), settings, HMENU(INT_PTR(id)), app, nullptr);
    SendMessageW(c, WM_SETFONT, WPARAM(f), TRUE);
    return c;
}

void show_settings() {
    if (settings) {
        if (IsIconic(settings)) ShowWindow(settings, SW_RESTORE);
        SetForegroundWindow(settings);
        return;
    }
    SystemDpi d;
    settings = make_window(L"ClearLockSettings", settings_proc, L"ClearLock Settings", WIDTH, HEIGHT, nullptr);
    const DWORD BTN = WS_TABSTOP | BS_PUSHBUTTON, CHK = WS_TABSTOP | BS_AUTOCHECKBOX;
    const int R = WIDTH - 20;
    auto heading = [](const wchar_t *t, int y) { control(L"STATIC", t, 0, 1, 20, y, 400, 22, bold_font); };

    heading(L"PIN", 100);
    control(L"STATIC", L"", 0, ID_PINTEXT, 20, 126, 330, 40);
    control(L"BUTTON", L"", BTN, ID_PIN, R - 218, 128, 104, 28);
    control(L"BUTTON", L"60-second test", BTN, ID_TEST, R - 106, 128, 106, 28);

    heading(L"Keyboard shortcut", 184);
    control(L"STATIC", L"", 0, ID_NOW, 20, 210, R - 20, 20);
    control(L"BUTTON", L"Ctrl", CHK | WS_GROUP, ID_CTRL, 20, 240, 54, 24);
    control(L"BUTTON", L"Alt", CHK, ID_ALT, 78, 240, 48, 24);
    control(L"BUTTON", L"Shift", CHK, ID_SHIFT, 130, 240, 58, 24);
    control(L"BUTTON", L"Windows key", CHK, ID_WIN, 192, 240, 106, 24);
    HWND key = control(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, ID_KEY, 304, 239, 66, 300);
    for (int i = 0; i < 38; ++i) {
        wstring n = i < 26 ? wstring(1, wchar_t('A' + i)) : L"F" + std::to_wstring(i - 25);
        SendMessageW(key, CB_ADDSTRING, 0, LPARAM(n.c_str()));
    }
    control(L"BUTTON", L"Save", BTN, ID_SAVE, R - 182, 238, 86, 28);
    control(L"BUTTON", L"Remove", BTN, ID_REMOVE, R - 88, 238, 88, 28);
    control(L"STATIC", L"", 0, ID_NOTE, 20, 274, R - 20, 20);

    heading(L"Screen", 316);
    control(L"BUTTON", L"Keep the screen on while ClearLock is locked", CHK, ID_AWAKE, 20, 340, R - 20, 24);
    control(L"STATIC", L"Pauses the screensaver, screen power saving and sleep until you unlock.", 0, 0, 38, 366, R - 40, 20);

    control(L"BUTTON", L"Start ClearLock with Windows", CHK, ID_START, 20, 412, R - 20, 24);
    control(L"STATIC", L"Keeps its icon near the clock. The keyboard shortcut only works while ClearLock is running.", 0, 0, 38, 438, R - 40, 20);

    heading(L"New versions", 486);
    control(L"BUTTON", L"Tell me when a new version is available", CHK, ID_UPDATES, 20, 510, R - 20, 24);
    control(L"STATIC", L"", 0, ID_STATUS, 20, 548, 370, 20);
    control(L"BUTTON", L"Download", BTN, ID_DOWNLOAD, R - 190, 543, 90, 28);
    control(L"BUTTON", L"Check now", BTN, ID_CHECK, R - 92, 543, 92, 28);

    control(L"BUTTON", L"Lock now", BTN, ID_LOCK, 20, 603, 104, 32);
    control(L"BUTTON", L"Close", BTN, IDCANCEL, R - 92, 603, 92, 32);

    Combo c = saved_combo();
    if (!c.key) c = suggestion();
    tick(ID_CTRL, c.mods & MOD_CONTROL);
    tick(ID_ALT, c.mods & MOD_ALT);
    tick(ID_SHIFT, c.mods & MOD_SHIFT);
    tick(ID_WIN, c.mods & MOD_WIN);
    SendMessageW(key, CB_SETCURSEL, c.key >= VK_F1 && c.key <= VK_F12 ? c.key - VK_F1 + 26 : c.key - 'A', 0);
    tick(ID_AWAKE, get_number(L"KeepScreenOn", 1));
    tick(ID_START, starts_with_windows());
    tick(ID_UPDATES, get_number(L"CheckUpdates", 1));
    refresh_pin();
    refresh_shortcut();
    picked_changed();
    if (saved_combo().key) shortcut_note(L"The shortcut only locks: unlock with your PIN.", false);
    refresh_updates();
    if (checking) EnableWindow(item(ID_CHECK), FALSE);
    ShowWindow(settings, SW_SHOW);
    SetForegroundWindow(settings);
    SetFocus(item(ID_PIN));
}

// ----------------------------------------------------------------- actions

void lock_now(int timeout, bool test) {
    lock::Result r = lock::run(check_pin, timeout, get_number(L"KeepScreenOn", 1));
    if (r == lock::FAILED) {
        say(nullptr, L"ClearLock could not lock", L"Windows did not let ClearLock take over the keyboard and mouse, so nothing was locked. "
            L"Security software may be blocking it.", TD_WARNING_ICON);
    } else if (test && r == lock::UNLOCKED) {
        say(nullptr, L"Your PIN works", L"ClearLock is ready to use. When it is locked for real there is no time limit: "
            L"it stays locked until you type your PIN.");
    } else if (test && r == lock::TIMED_OUT) {
        say(nullptr, L"The 60 seconds are over", L"Your keyboard and mouse work again. If you did type your PIN on the number pad and pressed the "
            L"number pad\u2019s Enter, do not lock without a time limit yet: set the PIN again and repeat the test.", TD_WARNING_ICON);
    }
    if (r == lock::UNLOCKED) after_unlock();
}

// false: closed without an answer.
bool offer_shortcut() {
    if (get_number(L"ShortcutAsked", 0) || saved_combo().key) return true;
    Combo c = suggestion();
    int a = ask(nullptr, L"Use " + label(c) + L" to lock?",
                L"ClearLock can wait near the clock and lock when you press these keys. The shortcut only locks. To unlock, type your PIN "
                L"on the number pad and press the number pad\u2019s Enter key.",
                {L"Yes\nClearLock will start with Windows, so the shortcut always works.", L"Choose another\nOpens ClearLock Settings.",
                 L"No thanks\nLock from the ClearLock icon instead."});
    if (!a) return false;
    if (a == 101 || (a == 100 && !use_combo(c))) {
        show_settings();
        if (a == 100) shortcut_note(label(c) + L" is already used by another program. Please pick another.", true);
        put_number(L"ShortcutAsked", 1);
        return false;  // they are busy choosing: do not lock now
    }
    put_number(L"ShortcutAsked", 1);
    return true;
}

void lock_or_set_up() {
    if (!pin_set()) {
        if (!choose_pin(nullptr) || !offer_shortcut()) return;
        int a = ask(nullptr, L"ClearLock is ready", L"Try it once with a time limit first, to be sure your number pad works with it.",
                    {L"Try it for 60 seconds\nLocks now. Unlock with your PIN, or wait for it to unlock by itself.", L"Not now"});
        if (a == 100) lock_now(60, true);
        return;
    }
    if (offer_shortcut()) lock_now(0, false);
}

void command(WPARAM what, LPARAM value) {
    if (lock::active()) return;
    if (what == CMD_HIDDEN) return;
    if (in_dialog) {
        if (what == CMD_QUIT) { PostQuitMessage(0); return; }
        if (pin_window) SetForegroundWindow(pin_window);
        return;
    }
    switch (what) {
    case CMD_LOCK: lock_or_set_up(); break;
    case CMD_TEST: if (pin_set()) lock_now(int(value), true); break;
    case CMD_TIMEOUT: if (pin_set()) lock_now(int(value), false); else lock_or_set_up(); break;
    case CMD_SETTINGS: show_settings(); break;
    case CMD_PIN: choose_pin(settings); if (settings) refresh_pin(); break;
    case CMD_QUIT: DestroyWindow(tray); break;
    }
}

void tray_menu() {
    HMENU m = CreatePopupMenu();
    wstring first = L"Lock now";
    if (shortcut_works) first += L"\t" + label(saved_combo());
    AppendMenuW(m, 0, CMD_LOCK, first.c_str());
    AppendMenuW(m, 0, CMD_SETTINGS, L"Settings\u2026");
    AppendMenuW(m, 0, CMD_PIN, pin_set() ? L"Change PIN\u2026" : L"Set PIN\u2026");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, 0, CMD_QUIT, L"Exit ClearLock");
    SetMenuDefaultItem(m, CMD_LOCK, FALSE);
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(tray);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, tray, nullptr);
    PostMessageW(tray, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (c) PostMessageW(tray, MSG_COMMAND, c, 0);
}

LRESULT CALLBACK tray_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    if (msg == taskbar) { add_tray(); return 0; }  // Explorer restarted
    switch (msg) {
    case WM_HOTKEY: command(CMD_LOCK, 0); return 0;
    case MSG_COMMAND: command(wp, lp); return 0;
    case MSG_TRAY:
        if (lock::active()) return 0;
        if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP) { if (!in_dialog) tray_menu(); else if (pin_window) SetForegroundWindow(pin_window); }
        else if (lp == NIN_BALLOONUSERCLICK && !balloon_link.empty()) open_link(balloon_link);
        return 0;
    case MSG_UPDATE: {
        auto *a = reinterpret_cast<Answer *>(lp);
        checking = false;
        ULONGLONG now = now_seconds(), next = now + (a->worked ? 24 * 3600 : 3600);
        put(L"CheckSet", REG_QWORD, &now, sizeof now);
        put(L"NextCheck", REG_QWORD, &next, sizeof next);
        if (a->worked) {
            put_text(L"LatestVersion", a->release.version);
            put_text(L"LatestTag", a->release.tag);
        }
        if (settings) {
            EnableWindow(item(ID_CHECK), TRUE);
            if (a->worked) refresh_updates(L" It is the newest version.");
            else if (a->asked) set_item(ID_STATUS, L"Could not check. Is the internet connected?");
        }
        if (a->worked && !a->asked && !lock::active()) tell_about_update();
        delete a;
        return 0;
    }
    case WM_DESTROY: {
        NOTIFYICONDATAW n = tray_data(0);
        Shell_NotifyIconW(NIM_DELETE, &n);
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE me, HINSTANCE, PWSTR, int) {
    app = me;
    WPARAM what = CMD_LOCK;
    LPARAM value = 0;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        wstring a = argv[i];
        if (a == L"--tray") what = CMD_HIDDEN;
        else if (a == L"--settings") what = CMD_SETTINGS;
        else if (a == L"--set-pin") what = CMD_PIN;
        else if (a == L"--quit") what = CMD_QUIT;
        else if (a == L"--timeout" && i + 1 < argc) {
            what = CMD_TIMEOUT;
            value = _wtoi(argv[++i]);
            if (value < 15 || value > 3600) {
                MessageBoxW(nullptr, L"The timeout must be 15 to 3600 seconds.", L"ClearLock", MB_ICONWARNING);
                return 1;
            }
        }
    }
    LocalFree(argv);

    // Only one ClearLock runs. A second one passes on the request and ends.
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\ClearLock.Running");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = nullptr;
        for (int i = 0; i < 50 && !(other = FindWindowW(TRAY_CLASS, nullptr)); ++i) Sleep(100);
        if (other) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
            PostMessageW(other, MSG_COMMAND, what, value);
            if (what == CMD_QUIT && p) WaitForSingleObject(p, 5000);  // so an installer can replace the file
            if (p) CloseHandle(p);
        }
        return 0;
    }
    if (what == CMD_QUIT) return 0;

    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartup(&token, &in, nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX cc = {sizeof cc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&cc);
    {
        SystemDpi d;
        dpi = int(GetDpiForSystem());
    }
    font = make_font(90, FW_NORMAL);
    bold_font = make_font(110, FW_SEMIBOLD);
    title_font = make_font(190, FW_SEMIBOLD);
    digit_font = make_font(170, FW_NORMAL);
    big_icon = HICON(LoadImageW(app, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    small_icon = HICON(LoadImageW(app, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    if (HRSRC r = FindResourceW(app, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10))) {
        DWORD size = SizeofResource(app, r);
        if (IStream *s = nullptr; SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &s))) {
            s->Write(LockResource(LoadResource(app, r)), size, nullptr);
            logo = Gdiplus::Image::FromStream(s);  // needs the stream for as long as it lives
        }
    }

    WNDCLASSW c = {};
    c.lpfnWndProc = tray_proc;
    c.hInstance = app;
    c.lpszClassName = TRAY_CLASS;
    c.hIcon = big_icon;
    RegisterClassW(&c);
    tray = CreateWindowExW(WS_EX_TOOLWINDOW, TRAY_CLASS, L"ClearLock", WS_POPUP, GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2, 0, 0, nullptr, nullptr, app, nullptr);
    add_tray();
    if (!register_saved())
        notice(L"The ClearLock shortcut is not working", L"Another program is using " + label(saved_combo()) + L". You can pick other keys in ClearLock Settings.");
    PostMessageW(tray, MSG_COMMAND, what, value);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (settings && IsDialogMessageW(settings, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (IsWindow(tray)) DestroyWindow(tray);
    delete logo;
    Gdiplus::GdiplusShutdown(token);
    CloseHandle(one);
    return 0;
}
