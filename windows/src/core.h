// Copyright (C) 2026 Shawn Clarady
// SPDX-License-Identifier: GPL-3.0-only
// Distributed without warranty; see LICENSE for details.
//
// The rules of ClearLock that do not depend on Windows, so they can be tested
// anywhere: the PIN buffer, number pad keys and version numbers.
#pragma once
#include <cstdlib>
#include <string>
#include <vector>

namespace core {

enum { KEY_NONE = -1, KEY_ENTER = 10, KEY_DELETE = 11 };

// Which number pad key is this? Uses the position of the key (scan code), so
// it works the same with Num Lock on or off. "extended" separates the number
// pad from the arrow keys and from the main Enter key. The numbers above the
// letters have other scan codes and are never accepted.
inline int numpad_key(unsigned scan, bool extended) {
    if (extended) return scan == 0x1C ? KEY_ENTER : KEY_NONE;
    switch (scan) {
    case 0x52: return 0; case 0x4F: return 1; case 0x50: return 2; case 0x51: return 3;
    case 0x4B: return 4; case 0x4C: return 5; case 0x4D: return 6;
    case 0x47: return 7; case 0x48: return 8; case 0x49: return 9;
    case 0x53: return KEY_DELETE;
    }
    return KEY_NONE;
}

// Same rules as on Linux: the last four digits count, decimal removes one,
// Enter submits and always clears.
struct PinBuffer {
    std::string digits;
    void key(int k) {
        if (k >= 0 && k <= 9) {
            digits += char('0' + k);
            if (digits.size() > 4) digits.erase(0, digits.size() - 4);
        } else if (k == KEY_DELETE && !digits.empty()) {
            digits.pop_back();
        }
    }
    std::string submit() { std::string d = digits; digits.clear(); return d; }
};

inline bool valid_version(const std::string &v) {
    int parts = 0;
    size_t i = 0;
    while (true) {
        size_t n = 0;
        while (i < v.size() && v[i] >= '0' && v[i] <= '9') { ++i; ++n; }
        if (n < 1 || n > 5 || ++parts > 4) return false;
        if (i == v.size()) return true;
        if (v[i++] != '.') return false;
    }
}

// Is a newer than b? 1.10 is newer than 1.9.
inline bool newer(const std::string &a, const std::string &b) {
    auto split = [](const std::string &v) {
        std::vector<int> n;
        size_t i = 0;
        while (i <= v.size()) {
            size_t dot = v.find('.', i);
            if (dot == std::string::npos) dot = v.size();
            n.push_back(std::atoi(v.substr(i, dot - i).c_str()));
            i = dot + 1;
        }
        n.resize(4);
        return n;
    };
    return split(a) > split(b);
}

struct Release { std::string version, tag; };

// Linux and Windows versions share one GitHub project, so the newest release
// may be Linux only. Look for the newest release that really has a Windows
// installer attached: .../releases/download/<tag>/ClearLock-Setup-<version>.exe
inline Release find_release(const std::string &json) {
    const std::string start = "/sclarady/clearlock/releases/download/", name = "/ClearLock-Setup-";
    Release best;
    std::string lower = json;
    for (char &c : lower) if (c >= 'A' && c <= 'Z') c += 32;
    for (size_t at = lower.find(start); at != std::string::npos; at = lower.find(start, at + 1)) {
        size_t from = at + start.size(), end = json.find('"', from);
        if (end == std::string::npos) break;
        std::string rest = json.substr(from, end - from);
        size_t slash = rest.find(name);
        if (slash == std::string::npos || rest.size() < 4 || rest.substr(rest.size() - 4) != ".exe") continue;
        std::string tag = rest.substr(0, slash);
        size_t v = slash + name.size();
        std::string version = rest.substr(v, rest.size() - 4 - v);
        bool safe = !tag.empty() && tag.size() < 60;
        for (char c : tag)
            safe = safe && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_');
        if (safe && valid_version(version) && (best.version.empty() || newer(version, best.version)))
            best = {version, tag};
    }
    return best;
}

}  // namespace core
