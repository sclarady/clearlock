// SPDX-License-Identifier: GPL-3.0-only
// The input lock itself. See lock.cpp.
#pragma once
#include <windows.h>
#include <string>

namespace lock {
enum Result { UNLOCKED, TIMED_OUT, FAILED, BUSY };
// Locks input and returns once it is unlocked. check() says whether a PIN is
// right. timeout is in seconds; 0 means no time limit.
Result run(bool (*check)(const std::string &), int timeout, bool keep_screen_on);
bool active();
}
