# Stage 0: what is proven on the PC

The test PC: Windows 10 22H2 19045.6456, UHD 630, 1920 x 1080 at 75 Hz (13.3 ms per redraw), 22 December 2026. The PC was busy during these runs, so repeat the timings on a quiet one. Older numbers came from a probe with a timing error.

## Capture (`CaptureTiming`, 300 runs)

| Step | Median | Slowest 1 in 100 |
|---|---|---|
| New duplication to its first picture | 11.6 ms | 31.1 ms |
| New duplication to our own copy | 20.8 ms | 34.2 ms |
| GDI BitBlt | 39.0 ms | 59.7 ms |

- The first frame was empty in 297 of 300. Skip it by `LastPresentTime` 0. A picture always followed.
- The screen changed by itself about every 40 ms, yet 95 of 100 pictures came within 18.5 ms. Making a duplication seems to cause a redraw, so a still screen should work. Inferred, not proven.

## Keeping our windows out of the picture (`ExcludeFromCapture`)

- `ShowWindow(SW_HIDE)` drops `WDA_EXCLUDEFROMCAPTURE` from windows that aren't layered. They then leave a black area, also when marked again before or after showing.
- Reliable in every round: layered windows, and DirectComposition windows that stay shown and are cloaked or emptied.
- It also holds for the first picture of a new duplication made after the window appeared. Tested with a 64-pixel square, not with a dim window over the whole screen.

## Following the screen and revealing (`FrameTiming`)

| Wait | Redraws missed of 300 |
|---|---|
| `DwmFlush` | 1 |
| Waitable swap chain | 6 |
| `WaitForVBlank` | 71 |

| Reveal | Call, median | Call to desktop picture, median / slowest 1 in 100 |
|---|---|---|
| Fill a DirectComposition window | 0.34 ms | 9.9 / 14.6 ms |
| Uncloak | 0.18 ms | 10.8 / 14.8 ms |
| `ShowWindow` | 0.92 ms | 13.1 / 15.5 ms |

The desktop picture is not yet the light on the screen; that comes later.

## Settings with Windows' own controls (`NativeSettings`)

- XAML Islands work in an unpackaged C++ program. First page 222 ms after main, 275 ms in dark.
- 19.8 MB private memory while open and the same once closed, so settings should be their own short-lived process.
- `ControlsWindow` paints the page and the title bar dark, which these controls don't do by themselves. Seen on the screen with `Showroom`, in light and dark. Not seen yet: high contrast, text size, scaling, the keyboard and Narrator.

## Shared capture (`src/capture`)

Built and tested in part. The tests ran while the PC was locked with its display off, so Windows redrew nothing. Followers still got a picture, through GDI. Not measured yet: how fast it is, whether a recording stays smooth while snips come and go, and a full-screen dim window kept out of the picture. `SharedCapture` measures all three on an unlocked PC.

## The research, checked

Three checkers tried to refute it. What changes the design:

- **Keys.** Never register raw keyboard input in the process with the key listener. Reports say the listener then goes silent while our own window has focus. Swallow a key only when the snip view is ready for it, otherwise Windows' tool gets it. Ask Windows whether Win and Shift are down, don't rely on our own bookkeeping.
- **Capture.** Don't wait inside `AcquireNextFrame` on a device that also draws. Layered windows are fine. The view must work by keyboard without focus, because Windows refuses focus over an open menu.
- **Clipboard.** Put the picture on it at once and for real, promise only the file, and replace the promise when the file is closed. Give each snip a number, so a late file never lands on a newer snip. The clipboard's file is our own copy, not the one in the chosen folder.

## Built since, tested without a screen

- `keys/KeyListener` with its rules in `core/SnipKeys`. It has never met Windows' own shortcut yet; `probes/sandbox` is ready for that.
- `core/Saving`: where snips go and what the preview says, with failures, waiting snips and leaving a series.
- `controls/ControlsWindow`: the window for Windows' own controls. 20 runs with three windows each opened and closed without a crash, never on the screen. How it looks, dark mode with its title bar, the keyboard, scaling and Narrator are still to be checked there. At first they drew only once, without words and icons, because the area for them was not visible before they were put into it. That was found on the screen on 23 December and fixed. Since then they also draw themselves into a picture without being shown, as long as the PC is unlocked with its display on.
- `link/Link`: messages between our processes, tested with two real ones.
- `src/ui`: the preview card, the toolbar and the panel, in light and dark, at any scaling and text size. The layouts need no Windows headers and are tested. `Pictures` draws all of them into files. The toolbar can look like the picked drawing or like Windows' own; its Windows values were read from Windows' files and still have to be compared on the screen. No window shows any of it yet.
- `core/Settings` and `settings/SettingsStore`: every switch, the looks and the folders, kept in the registry. Reading them all takes 0.04 ms.
- `text/English.inc`, `theme/Look.h` and `theme/AccentLine`. For any accent, a line with its edge has a contrast of at least 3.3 to 1 on the dimmed screen. Where nothing is dimmed, as around a recording, this PC's blue falls to 2.1 to 1 on middle gray.
- `files/SnipFiles`: every snip is on our own disk first, then in the chosen folder. Ended at each of 20 moments before and after a write, it lost nothing. A full-screen PNG takes 30 to 45 ms.
- `ui/PreviewWindow`: 5.4 ms at the median from the call to the drawn card, 12 ms at the slowest of 20, with the display off. The very first one after the start took 14 to 42 ms, nearly all of it drawing. Drawing a hidden card beforehand didn't help. To be looked at again with the display on.
- `app/App`: the whole way of a snip and a GIF, with 20 snips in a row, a folder that disappears, a restart in between, and the hand-over with the editor.
- `app/Program`: `Snipping.exe` as real processes that start each other. The app answers 60 ms after its start.
- `settings/SettingsWindow`: every switch was flipped through Windows' own controls and arrived in the registry. The first page is there after about 75 ms, not counting the start of the process and the controls.
- `view/SnipScene` and `view/SnipPicture`: how the snip view behaves and which picture it takes, without the window. Cutting a freeform snip out of a full screen takes 5 ms.
- `draw/DrawWindow`: Windows' own ink controls work in a window of ours, and Windows draws the same strokes into the file. Since then they become marks as they are finished, see AGENTS.md. 20 ms for a full screen and 60 ms for a 4K one, twice that with packing. The window is there about 120 ms after its process starts. Strokes were put there by the tests, since drawing by hand needs the screen. The highlighter leaves black text as it is.
- `ui/PinWindow`: a pin of a small snip is there after 5 to 11 ms, one of a full screen after 24 to 40 ms. Zooming a full-screen pin takes 23 ms for each step, most of it Windows copying the picture back and forth, and fading 0.1 ms. Moving only moves the window. DirectComposition could zoom without redrawing, if that turns out too slow on the screen.
- `clipboard/Clipboard`: tested on 23 December in a window station of its own, so the clipboard in use was never touched. It can only run while the PC is unlocked.

## Taking a stuck snip view off the screen (`StuckWindow`)

Half proven. With the window's own thread hung, another thread can cloak it, make it transparent or empty its picture. Each call returned within 1 ms, and Windows then reported the window as cloaked. The PC was locked, so whether the picture really goes, and stays gone once Windows takes the program for hung, is not known yet.

## Not run

- Win+Shift+S, Win+Shift+0 to 9 and the clipboard: they need Windows Sandbox, which needs a restart.
- A quiet repeat of the timings. A try on 23 December was thrown away, because the PC was locked with its display off. The probes now refuse to run like that.
- Pins on every desktop, and Windows' own snipping bar on screen.
