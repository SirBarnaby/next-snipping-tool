# State on 23 December 2026

`.\Build.ps1` builds it and runs 37 tests. One of them, for the clipboard, is skipped while the PC is locked.

## There

The whole way of a snip after it is taken, the preview's menu, the settings window, the program with start at sign-in, "Save snips here" in File Explorer, Win+Shift+F, drawing on a snip, pins, and the behaviour of the snip view. All of it was tested without anything on the screen. `Snipping.exe` starts, but takes no snip yet and leaves Win+Shift+S to Windows.

## Waits for the real screen

The PC has to be unlocked, and the GIF recorder's 12-second recording comes first.

1. `ShortcutTest` in Windows Sandbox, which needs the restart first.
2. `ClipboardTests`.
3. `CaptureTiming` and `SharedCapture` on a quiet PC. They settle whether the view may dim the live screen before its picture is there.
4. `StuckWindow`, with and without `noghosts`. Only if it works may the program restart itself when the view hangs.
5. `NativeSettings seen` and the settings window, in light and dark.
6. Windows' own snipping bar and notification beside ours: size, place, dimming, colors.
7. Pins on every desktop, and how it feels to move, zoom and fade them.
8. Drawing by hand, with the mouse and, if there is one, a pen: `InkCanvas` has only had strokes from tests so far.

## Still to build

- The window of the snip view, and tying it to the shortcut.
- The preview's names for Narrator. Dragging the file out of it is written, but needs a real mouse to try.
- Setup and removal.
- The recorder's part: its page in settings, its buttons, its editor in `app::run()`.

## Open

The app's name, the publisher's name, the toolbar's size.
