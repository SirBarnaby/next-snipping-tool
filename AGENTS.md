# Working in this repository

One product, two lines of work:

| Branch | Owns |
|---|---|
| `main` | The app: keys, capture, overlay, preview, clipboard, folders, pins, settings, setup |
| `gif-recorder` | Recording to GIF (Win+Shift+G), in its own worktree. Code under `src/recorder/` |

## Shared pieces

- `snip::Image` (`src/core/Image.h`) is the one picture type. Don't add a second pixel buffer type. The one exception is `gif::Picture`, which has a value for "nothing yet" and never leaves `src/recorder/gif/`.
- Screen capture, the overlay window, settings and theme are built once, on `main`. If the recorder needs something from them, ask for it there.
- Merge `main` into `gif-recorder` often. The recorder reaches `main` only when its tests pass.

Capture, as agreed with the recorder: one-shot and continuous modes per monitor; the GPU texture with dirty and move rectangles and the present time in QPC ticks; the pointer delivered separately as position and shape; and a clear signal when capture is lost. A frame is only valid until it is released, so copy what you need first.

## Style

- C++20. Namespace `snip`, the recorder in `snip::recorder`.
- Types, constants and file names in PascalCase, functions and variables in camelCase, private members with a trailing underscore. Include paths start at `src/`.
- Every handle and COM object has an owner that releases it. Exceptions are for failures the caller cannot continue from, and never leave a window procedure, a hook or a COM call.
- Tests are plain programs run by ctest, using `tests/Check.h`. No test framework, nothing downloaded.
- Every target links `snip_options`.

## Rules

- Nothing that presses keys, moves the mouse or touches the clipboard runs on the desktop in use. It runs in Windows Sandbox with clipboard sharing off.
- Do not close, restart or attach to programs you did not start.
- Never assume 60 Hz. Read the display's rate and wait for its frames; state timings in milliseconds and in frames.
- Text a user can see is short, plain and about what they get. No internal names, no error codes on their own, no jokes.
- Capture on the graphics chip that drives the screen.

## Before a commit

`.\Build.ps1` passes with no warnings. New behaviour has a test, or a probe when only a real screen can show it.

`docs/stage0.md` says what was measured.
