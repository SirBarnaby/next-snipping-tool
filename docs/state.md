# State on 23 December 2026

Everything runs on the test PC. `.\Build.ps1` builds it and runs 72 tests. One of them, for the clipboard, only runs while the PC is unlocked.

## There

A snip from Win+Shift+S to the file, with its preview, clipboard, folders, drawing and pins, and a GIF from Win+Shift+G to its editor. The settings window, start at sign-in and "Save snips here" in File Explorer. All of it was tested without anything on the screen. `Snipping.exe` does all of this, but nobody has used it by hand yet.

## Waits for the real screen

The PC has to be unlocked with nobody using it, and not under load for anything that is timed.

1. `ShortcutTest` in Windows Sandbox (`probes\sandbox\Run-InSandbox.ps1 ShortcutTest`), which needs the restart first. It also tries the choosing of new keys, as the settings window does it.
2. `CaptureTiming` and `SharedCapture`. They settle whether the view may dim the live screen before its picture is there.
3. `StuckWindow`, with and without `noghosts`. Only if it works may the program restart itself when the view hangs.
4. Done: settings, drawing, preview and pins were looked at with `Showroom`, which shows them only while nobody uses the PC and keeps pictures of these windows alone. With `unseen` it draws settings and drawing into pictures without showing them, also while the PC is used.
5. Windows' own snipping bar and notification beside ours: size, place, dimming, colors.
6. Pins on every desktop, and how it feels to move, zoom and fade them.
7. Drawing by hand, with the mouse and, if there is one, a pen: `InkCanvas` has only had strokes from tests so far.

## Still to build

- Tooltips for the toolbar of the snip view, and its names for Narrator.
- Starting again when the snip view hangs, once `StuckWindow` has shown that its window can be taken off the screen.
- The preview's names for Narrator. Dragging the file out of it is written, but needs a real mouse to try.
- Setup and removal.
- A pinned GIF that plays, with the recorder's own player.

## Open

The app's name, the publisher's name, the toolbar's size.
