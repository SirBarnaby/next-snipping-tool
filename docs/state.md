# State on 23 December 2026

Everything runs on the test PC. `.\Build.ps1` builds it and runs 70 tests. One of them, for the clipboard, only runs while the PC is unlocked.

## There

The whole way of a snip after it is taken, the preview's menu, the settings window, the program with start at sign-in, "Save snips here" in File Explorer, the shortcuts and the page to change them, drawing on a snip, pins, and the behaviour of the snip view. The GIF recorder and its editor are in the program since 23 December, but nothing starts a recording yet. All of it was tested without anything on the screen. `Snipping.exe` starts, but takes no snip yet and leaves Win+Shift+S to Windows.

## Waits for the real screen

First of all `ClipboardTests`, which skips itself while the PC is locked. The clipboard was changed on 23 December without it.

The PC has to be unlocked with nobody using it, and not under load for anything that is timed.

1. `ShortcutTest` in Windows Sandbox (`probes\sandbox\Run-InSandbox.ps1 ShortcutTest`), which needs the restart first. It also tries the choosing of new keys, as the settings window does it.
2. `CaptureTiming` and `SharedCapture`. They settle whether the view may dim the live screen before its picture is there.
3. `StuckWindow`, with and without `noghosts`. Only if it works may the program restart itself when the view hangs.
4. Done: settings, drawing, preview and pins were looked at with `Showroom`, which shows them only while nobody uses the PC and keeps pictures of these windows alone. With `unseen` it draws settings and drawing into pictures without showing them, also while the PC is used.
5. Windows' own snipping bar and notification beside ours: size, place, dimming, colors.
6. Pins on every desktop, and how it feels to move, zoom and fade them.
7. Drawing by hand, with the mouse and, if there is one, a pen: `InkCanvas` has only had strokes from tests so far.

## Still to build

- The window of the snip view, and tying it to the shortcut.
- The preview's names for Narrator. Dragging the file out of it is written, but needs a real mouse to try.
- Setup and removal.
- The recorder's part: one class that takes an area and runs the recording and the editor. The app calls it from Win+Shift+G, the toolbar and the notification area. Until then the program doesn't ask Windows for Win+Shift+G.
- A pinned GIF that plays, with the recorder's own player.

## Open

The app's name, the publisher's name, the toolbar's size.
