# State on 25 December 2026

Version 1.0 of "The Next Snipping Tool" is out, and this is 1.0.1, its first update. `.\Build.ps1` builds it and runs 91 tests. One of them, for the clipboard, only runs while the PC is unlocked.

## There

A snip from Win+Shift+S to the file, with its preview, clipboard, folders, drawing and pins, and a GIF from Win+Shift+G to its editor. The settings window, start at sign-in and "Save snips here" in File Explorer. All of it was tested without anything on the screen. The journeys in `probes` do all of it with a real mouse and keyboard on a machine of GitHub's. Nobody has used it by hand yet.

## Waits for the real screen

The PC has to be unlocked with nobody using it, and not under load for anything that is timed.

1. Done: `ShortcutTest` passed on the test PC as a guest, and it passes on a machine of GitHub's with each push. Windows Sandbox would need a restart and isn't needed any more.
2. Done: `ViewSpeed`, `SharedCapture` and `CaptureTiming`, at 75 Hz and with every core busy. The screen is dimmed 18 ms after the app hears of the shortcut, 21 ms at most. The first snip after a start took 81 ms, until the view drew its toolbar and panel once at its start. Now it takes 12 to 20 ms. The snip is in memory 2 ms after the button is let go.
3. Done: `StuckWindow`, with and without `noghosts`. On GitHub's machine (Windows Server 2022, no graphics chip) cloaking takes a hanging window off the screen after 47 ms, and it stays away. Windows 10 does the same, after 12 to 35 ms. The restart after a hang relies on that.
4. Done: settings, drawing, preview, pins and the snip view were looked at with `Showroom`, which shows them only while nobody uses the PC and keeps pictures of these windows alone. With `unseen` it draws settings and drawing into pictures without showing them, also while the PC is used.
5. Done for Windows' own snipping bar: its buttons are 48 pixels, one pixel from the top, it dims by 60% and follows light and dark as chosen for apps. It takes about 640 ms to come. It has the same gray, #BABABA, whether black, white, red, blue or green is behind it. Our toolbar in that look differs from it by 3 of 255 at most, in every pixel, at 100% and in light. Its notification is still to be compared.
6. Pins on every desktop, and how it feels to move, zoom and fade them.
7. Drawing with a pen. The mouse draws with every tool in `SnipJourney` and `LooksJourney`.

## Still to build

- Everything promised for the first version is written, and all of it has passed `SnipJourney` with a real mouse and keyboard.
- Signing the program and its setup file, which needs a certificate. The publisher has the app's name for now.
- The dark color of the toolbar in the look of Windows is worked out from the light one (`look::Dark.windowsToolbar`). It still has to be compared with Windows' own.

## Open

A certificate, the toolbar's size (56 pixels now, 48 in Windows' own), and a public download.
