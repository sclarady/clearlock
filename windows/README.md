# ClearLock 1.7 for Windows

**Lock your input. Not your view.**

ClearLock locks the keyboard, mouse and touchscreen while everything on the screen stays visible. Unlock with a four-digit PIN on the number pad, then the number pad's Enter key.

**You must have a number pad. The numbers above the letters will not work.** A USB number pad is fine.

Needs 64-bit Windows 10 or Windows 11. Installing does not need an administrator.

## Install

Run `ClearLock-Setup-1.7.exe`. The installer is not signed, so Windows may show "Windows protected your PC". Choose **More info**, then **Run anyway**, if you downloaded it from the official ClearLock page.

The first time you open ClearLock you choose a PIN on the number pad. This also proves that your number pad works. ClearLock then offers a keyboard shortcut and a 60-second test.

## Use

- **Lock:** open ClearLock from the desktop or Start menu, press the shortcut (Ctrl + Alt + L is suggested), or choose **Lock now** from the icon near the clock.
- **Unlock:** type the PIN on the number pad, then the number pad's Enter. The number pad's decimal key removes the last digit. Num Lock can be on or off.
- **Settings:** open **ClearLock Settings** from the Start menu, or click the icon near the clock. There you can change the PIN or shortcut, keep the screen on while locked, start ClearLock with Windows, and check for new versions.

The shortcut only works while ClearLock is running, so saving one also starts ClearLock with Windows.

## If you cannot unlock

Press **Ctrl + Alt + Del** and sign out or restart. Windows does not let any program block those keys. Unsaved work may be lost.

ClearLock always lets go of the keyboard and mouse if it stops running, even after a crash.

## What Windows does not let ClearLock block

- **Ctrl + Alt + Del** and **Windows key + L**. After you return, ClearLock is still locked.
- The power button, and keys such as volume on some keyboards and headsets.
- Some touchpad and touchscreen gestures.

## This is not a security lock

It stops accidents, not intruders. The screen stays visible, the PIN has only 10,000 possibilities, and there is no limit on attempts. Use the Windows lock screen for security.

## New versions

At most once a day, after you unlock, ClearLock asks GitHub whether there is a newer Windows version, and shows a notice if so. It never downloads or installs anything, and sends nothing about you beyond what any visit to a website does. You can turn this off in Settings.

## Remove

Uninstall ClearLock from Windows Settings, Apps. This also removes the PIN and settings.

## Command line

`ClearLock.exe` locks. Options: `--settings`, `--set-pin`, `--timeout 60` (15 to 3600 seconds), `--tray` (start without locking), `--quit`.

## Build from source

On Debian or Ubuntu: `sudo apt install g++-mingw-w64-x86-64 nsis`, then `./build.sh`. The installer appears in `out`.

## License

Copyright (C) 2026 Shawn Clarady. GPL-3.0-only; see LICENSE. No warranty. If ClearLock helped you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/sclarady).
