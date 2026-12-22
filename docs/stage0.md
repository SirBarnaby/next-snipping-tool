# Stage 0: what is proven on the PC

Test PC: Windows 10 22H2 19045.6456, UHD 630, 1920 x 1080 at 75 Hz (13.3 ms per redraw), 22 December 2026. The PC was busy during these runs, so repeat the timings on a quiet one.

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
- To solve: the page background and the title bar stay white in dark mode. We must paint the page ourselves.
- Not tested: live theme change, high contrast, text size, scaling, keyboard, Narrator.

## Not run

- Win+Shift+S, Win+Shift+0 to 9 and the clipboard: they need Windows Sandbox, which needs a restart.
- Pins on every desktop, and Windows' own snipping bar on screen.
