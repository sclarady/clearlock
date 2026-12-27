#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Builds ClearLock.exe and its installer on Debian or Ubuntu.
set -e
cd "$(dirname "$0")"
mkdir -p out
g++ -std=c++17 -Wall tests/test_core.cpp -o out/test_core && out/test_core && rm out/test_core
T=x86_64-w64-mingw32
$T-windres -I res res/app.rc -O coff -o out/app.res
$T-g++ -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -s \
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNTDDI_VERSION=0x0A000006 \
  src/main.cpp src/lock.cpp out/app.res -o out/ClearLock.exe \
  -lcomctl32 -lgdiplus -lgdi32 -lmsimg32 -lshell32 -lole32 -lbcrypt -lwinhttp -ladvapi32 -luuid
rm out/app.res
makensis -V2 installer.nsi
ls -l out
