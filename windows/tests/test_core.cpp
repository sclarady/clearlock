// SPDX-License-Identifier: GPL-3.0-only
#include "../src/core.h"
#include <cstdio>
static int bad = 0;
#define T(x) do { if (!(x)) { ++bad; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
using namespace core;
int main() {
    T(numpad_key(0x4F, false) == 1); T(numpad_key(0x4F, true) == KEY_NONE);   // End key
    T(numpad_key(0x02, false) == KEY_NONE);                                    // 1 above the letters
    T(numpad_key(0x1C, true) == KEY_ENTER); T(numpad_key(0x1C, false) == KEY_NONE);  // main Enter
    T(numpad_key(0x53, false) == KEY_DELETE); T(numpad_key(0x53, true) == KEY_NONE); // Delete key
    PinBuffer p;
    for (int k : {9, 9, 1, 2, 3, 4}) p.key(k);
    T(p.submit() == "1234"); T(p.submit() == "");
    for (int k : {1, 2, 3, 5, int(KEY_DELETE), 4}) p.key(k);
    T(p.digits == "1234"); p.key(KEY_DELETE); T(p.digits == "123");
    PinBuffer q; q.key(KEY_DELETE); T(q.digits.empty());
    T(valid_version("1.7")); T(valid_version("1.7.0.12")); T(!valid_version("")); T(!valid_version("1."));
    T(!valid_version("1.7-1")); T(!valid_version("1.2.3.4.5")); T(!valid_version("123456"));
    T(newer("1.10", "1.9")); T(newer("1.7.1", "1.7")); T(!newer("1.7", "1.7.0")); T(!newer("1.6", "1.7"));
    std::string b = "{\"browser_download_url\":\"https://github.com/sclarady/ClearLock/releases/download/";
    T(find_release(b + "v1.9/clearlock_1.9-1_all.deb\"}").version == "");
    Release r = find_release(b + "v1.9/clearlock_1.9-1_all.deb\"}," + b + "v1.8/ClearLock-Setup-1.8.exe\"}," + b + "windows-1.10/ClearLock-Setup-1.10.exe\"}");
    T(r.version == "1.10" && r.tag == "windows-1.10");
    T(find_release(b + "v1/../x/ClearLock-Setup-9.exe\"}").version == "");
    T(find_release(b + "v1/ClearLock-Setup-abc.exe\"}").version == "");
    T(find_release("").version == ""); T(find_release(b).version == "");
    printf(bad ? "%d failed\n" : "All core tests passed\n", bad);
    return bad != 0;
}
