# ClearLock 1.8

**Lock your input. Not your view.**

![ClearLock](branding/ClearLock_Logo.png)
<h1>You Must Have A Number Keypad. The Numbers at the top of the keyboard WILL NOT WORK.</h1>

**ClearLock runs on Linux and on Windows.** Download either one from the [Releases page](https://github.com/sclarady/clearlock/releases):

- **Linux:** the `.deb` package. The rest of this page is about the Linux version.
- **Windows 10 and 11 (64-bit):** `ClearLock-Setup-1.7.exe`. See the [Windows guide](windows/README.md). Its source code is in the [windows](windows) folder.

ClearLock temporarily grabs supported local keyboard, mouse and touchscreen devices while keeping your desktop visible. Unlock with a four-digit numeric keypad PIN and keypad Enter. Developed for KDE Plasma on Wayland; version 1.3 was tested on Kubuntu. Other desktops and distributions are not certified.

## Install or upgrade

From the directory containing the package:

```sh
sudo apt install ./clearlock_1.8-1_all.deb
```

Requires Python 3, python3-evdev, sudo, Konsole (PIN setup), xdg-user-dirs, PyQt (shortcut window) and a physical numeric keypad. APT installs dependencies. A new install stops with a warning if no number pad is found; plug one in and try again. Some laptop keyboards report a number pad they do not have, and those cannot be caught. Existing PINs are retained. Members of the sudo group can activate the fixed root-owned script without a password.

## Set up and use

Open **ClearLock PIN Setup** in the application menu, or run:

```sh
sudo /usr/bin/python3 -I /usr/libexec/clearlock/neon_input_lock.py --set-pin
```

Choose and confirm four digits. For a first test, save your work and run:

```sh
sudo /usr/bin/python3 -I /usr/libexec/clearlock/neon_input_lock.py --timeout 60
```

Use the numeric keypad to enter the PIN, then keypad Enter. Keypad decimal removes the last digit. The test releases input after 60 seconds. For normal operation, use the ClearLock desktop icon, application menu or `clearlock` command. Normal activation has no automatic timeout. The desktop stays visible; keyboard LEDs are preserved on a best-effort basis.

## Keyboard shortcut

The first time you open ClearLock it offers to set up **Super (Windows key) + Shift + L** as the shortcut that activates it. You can accept it, choose another, or skip it. ClearLock checks that the keys are not already in use, then locks as usual once you answer.

To change or remove the shortcut later, open **ClearLock Settings** from the application menu, or run `clearlock-shortcut`. The shortcut only locks: unlock with your PIN on the number pad, then keypad Enter.

Automatic setup supports KDE Plasma, Cinnamon, GNOME and XFCE. On other desktops ClearLock shows how to add the shortcut yourself, using the command `/usr/bin/clearlock`.

## Screensaver and lock screen

While ClearLock is locked, it keeps the screen on: the screensaver, the system lock screen and monitor power saving are paused, so whatever you are watching stays visible. They come back as soon as you unlock. To turn this off, open **ClearLock Settings** and untick **Keep the screen on while ClearLock is locked**.

This works on KDE Plasma, Cinnamon, GNOME, XFCE and MATE. Because the system lock screen does not start while ClearLock is locked, anyone nearby can see the screen for as long as it stays locked.

## New versions

At most once a day, after you unlock, ClearLock asks GitHub for the number of the newest release. If there is a newer one, it shows a notice with an **Update now** button, which downloads the new version, checks it, asks for your password and installs it. Nothing is installed until you click it, and it sends nothing about you beyond what any visit to a website does. To check right away, or to turn this off, open **ClearLock Settings**.

## Troubleshooting

If the desktop shortcut is absent, log out and back in, or run `clearlock-desktop-icon` as your regular user. Existing shortcuts are not overwritten. KDE autostart recreates a missing shortcut; disable ClearLock Desktop Shortcut Setup in Autostart to prevent this. If an old manually installed shortcut uses another command or icon, update it manually. If activation fails, run `clearlock` in a terminal to see errors. Use the safety timeout when testing new hardware. Do not rely on the utility if any input device remains active.

## Remove

```sh
sudo apt remove clearlock
```

`sudo apt purge clearlock` removes packaged configuration, but the PIN, desktop icons and keyboard shortcut remain. Remove the keyboard shortcut with ClearLock Settings before uninstalling, and the others manually if desired. The PIN at `/etc/neon-input-lock/pin.json` may also be shared with an earlier manual installation.

## Security limitations

This is not a secure session locker. Screen contents remain visible; remote input, unsupported or newly connected devices, privileged processes and other access paths may bypass it. The PIN is shared system-wide and has only 10,000 possibilities; there is no attempt throttling. Device discovery can skip inaccessible devices. A disconnected keypad can prevent normal unlocking. Use your desktop's normal screen lock for security. By default ClearLock pauses that lock screen while it is locked. The package has not received an independent security audit. Test in a VM or with a recovery path before relying on it.

## Build from source

On Debian/Ubuntu with `dpkg-deb` installed, run `./build.sh`. The complete package source tree is in `package/`. The build uses no network. The bundled quick-start PDF is the original 1.3 guide; use the 1.8 install command above and these security notes in preference to the older guide.

## License and support

Copyright (C) 2026 Shawn Clarady. Software licensed under GPL-3.0-only; see LICENSE. No warranty. If this app helped you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/sclarady). Donations are optional; no payment is required. Branding and documentation are included for this release; third-party rights and asset licensing should be reviewed before public publication.
