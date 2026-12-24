# State on 23 December 2026

Everything runs on the test PC. `.\Build.ps1` builds it and runs 75 tests. One of them, for the clipboard, only runs while the PC is unlocked.

## There

A snip from Win+Shift+S to the file, with its preview, clipboard, folders, drawing and pins, and a GIF from Win+Shift+G to its editor. The settings window, start at sign-in and "Save snips here" in File Explorer. All of it was tested without anything on the screen. `Snipping.exe` does all of this, but nobody has used it by hand yet.

## Waits for the real screen

The PC has to be unlocked with nobody using it, and not under load for anything that is timed.

1. Done: `ShortcutTest` passed on the test PC as a guest, and it passes on a machine of GitHub's with each push. Windows Sandbox would need a restart and isn't needed any more.
2. `CaptureTiming` and `SharedCapture`. They settle whether the view may dim the live screen before its picture is there.
3. `StuckWindow`, with and without `noghosts`. On GitHub's machine (Windows Server 2022, no graphics chip) cloaking takes a hanging window off the screen after 47 ms, and it stays away. The restart after a hang relies on that, and Windows 10 still has to confirm it.
4. Done: settings, drawing, preview, pins and the snip view were looked at with `Showroom`, which shows them only while nobody uses the PC and keeps pictures of these windows alone. With `unseen` it draws settings and drawing into pictures without showing them, also while the PC is used.
5. Done for Windows' own snipping bar: its buttons are 48 pixels, one pixel from the top, it dims by 60% and follows light and dark as chosen for apps. It takes about 640 ms to come. What is behind it shines through, blurred. Its notification is still to be compared.
6. Pins on every desktop, and how it feels to move, zoom and fade them.
7. Drawing by hand, with the mouse and, if there is one, a pen: `InkCanvas` has only had strokes from tests so far.

## Still to build

- Promised to the user and not there yet, in this order: recent snips, R for the last area again, arrow, box, text and blur in drawing, Copy text from a snip, C for the color, a switch for the pointer in snips.
- Dragging the file out of the preview is written, but needs a real mouse to try.
- Signing the program and its setup file, which needs a certificate in the publisher's name.
- The toolbar in the look of Windows lets the screen shine through, blurred. How much of its colors is left is still a guess (`look::toolbar::TintShare`, `ColorShare`), until Windows' own was measured over other colors than white.

## Open

The app's name, the publisher's name, the toolbar's size.
