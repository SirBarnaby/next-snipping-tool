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

### Pictures of the screen

`capture::ScreenCapture` (`src/capture/ScreenCapture.h`) is the only one that asks Windows for pictures, one for each screen. A snip and a recording both follow it, at the same time if need be.

- Derive from `Follower`, call `follow()`, keep the `Following` for as long as you want frames. Without followers it does nothing.
- Calls come on the capture's thread. Be quick, and don't follow or leave from inside one.
- A frame's picture is on the graphics chip and yours to keep. `PictureReader` brings part of it into an `Image`.
- `nextLook()` says when you want the next frame. Changes until then are put together in `changed`.
- Pictures have pixels of their own, from 0, 0. `ScreenPicture::part()` turns an area of the desktop into them. This PC has one screen, where a forgotten shift would not show.
- The pointer is never in the picture. It comes beside it, with its shape as Windows gives it.
- After `lost(Loss::Screen)` frames come again by themselves, also when the screen has another size or place. Each picture says which. After `lost(Loss::Graphics)` make the device and the capture again.
- Our own windows use `keepOutOfPictures()` (`src/win/OutOfPictures.h`), on layered windows only. They are missing from snips and recordings alike.
- Times come from `snip::now()` (`src/win/Clock.h`).
- A turned screen comes as people see it: picture, changed areas and pointer. `ScreensJourney` tries that with a second screen that Windows turns.
- If Windows takes a duplication back twice without a picture, the pictures come from GDI and name the whole screen as changed. An upright screen on GitHub's machine is like that.

### How things look

- `src/theme/Look.h` has every color and size, `src/text/English.inc` every word.
- `readWindowsLook()` (`src/win/WindowsLook.h`) reads what is set in Windows: light or dark for apps and for Windows, accent, text size, high contrast and animations. `WindowsLookWatch` follows it: wait for `changed()`, then ask `readAgain()`.
- A window that we draw ourselves gets its tooltips from `ui::Tips` and tells Narrator what is in it with `ui::WindowAutomation`. Whoever draws the same thing again and again keeps a `ui::Painter`.
- `src/ui/Canvas.h` draws fills, words, icons and pictures. Layouts are kept apart from drawing, so they can be tested.

### How things move

- `src/theme/Motion.h` has every length and every curve, most of them Windows' own, read from its files or from film. A new motion gets its numbers there. `motion::Moving` says where something is now, and one that turns round halfway goes on from there.
- Nothing waits for a motion. A press, a key or a drag counts from the first moment, and what is closed is gone for everything but the eye: the mouse goes through it, and the next snip doesn't have it.
- If `WindowsLook::animations` is off, nothing moves at all.
- `graphics::Composition` (`src/graphics/Composition.h`) hands a motion to Windows, which then moves the picture by itself on the graphics chip. It moves, fades and turns groups of layers, and `restsAt()` says when all of that is over. The snip view, the card that sways and a pin that leaves use it. Making the graphics chip ready takes 25 ms, so whoever may have to move something soon holds a `graphics::DeviceAhead`.
- `Redraws` (`src/win/Redraws.h`) calls back once for each new picture of the screen, for a window that has to be moved or drawn by us. Go by the clock and not by the number of calls.
- A window that can't be moved like that itself gets a picture over it with `ui::makePictureWindow()`. Take the window away only after `UntilSeen` redraws, or it flickers. With `letMouseThrough()` (`src/win/ClickThrough.h`) clicks go on to other programs.
- A button that is held down goes back a little, as Windows' own do. Whoever draws a button makes a `Canvas::Held` for it first.

### Windows with Windows' own controls

The settings window, the GIF editor and the window for drawing use `controls::ControlsWindow` (`src/controls/ControlsWindow.h`), each in a process of its own.

- Make one `Controls` first, then the window. Give it content with `setContent()`, then `show()` and `run()`. In CMake call `snip_use_controls(target)`, which adds the manifest that Windows insists on.
- It follows light and dark, scaling, size, Tab going round, Alt+F4 and menus that close when the window moves. `onClosing()` can keep it open to ask a question first. Dialogs need `root().XamlRoot()`.
- After a click on nothing no control has the keyboard. `onKey()` hears of the keys then, and without it they are lost.
- `onWindowsEnds()` says what would be lost when Windows shuts down. Windows then waits, and the window asks as if it were closed by hand.
- With `unseen` it works without ever reaching the screen, which the tests use. Tips come through `setTip()`, because they have windows of their own.
- `controls/Parts.h` has small helpers: finding a part by its name, the mouse pointer, what Narrator should say by itself, and an `Image` for the window. `CropFrameView` draws the frame for cropping, `SaveQuestion` asks before closing.
- Such a process ends with `Controls::endProcess()` and not by returning, once everything of ours is done. Otherwise it hangs inside Windows now and then, without a window, and that window can't be opened again.

### Talking between our processes

`link::Link` (`src/link/Link.h`) carries a `Message` from one process to another. Settings don't go this way: they are in the registry, where everyone hears of a change.

- `send()` says whether the other side has taken the message. Whoever hears one only notes what to do and answers later.
- `GifNotSaved` from the app comes in three kinds. By itself: the app has the file and tries again. With `isLost`: it couldn't even keep the file, so the changes are only in the editor. With `isCopy`: it was for the clipboard, and nobody tries that again.
- The app alone decides where a finished GIF goes. The editor writes it into the app's own folder, closes it and sends `SaveGif` or `CopyGif`. Once that is taken, the file is the app's. The answer says where the GIF is now, in `saved`.
- The editor sends the last `saved` back with every save, so an app that was started again knows the place too. The app writes over that file only if its stamp is still the same. Otherwise it is someone else's, and the GIF gets a name of its own beside it.
- If the app is gone, the editor keeps the file, starts the app and sends again.
- An editor whose window is closed goes on until the new GIF is written. If that fails it sends `GifNotSaved`, and the app's card offers Edit, which is `ShowEditor`. Closing that card is `EndEditor`. Closing any other card never ends an editor.

### The main program

`app::App` (`src/app/App.h`) is what a snip or a GIF goes through once it is taken: preview, clipboard, folder, and what the person does with it afterwards. It decides nothing about saving itself; `core/Saving` does.

- Everything happens on the main thread. What other threads report comes through `Inbox`, in order.
- Whatever opens something, such as a folder picker or another process, is a door that is handed in. So tests go through whole journeys without anything appearing.
- `files::SnipFiles` keeps our own copy of a snip as a PNG, whatever its file in the person's folder is. The ending of that file says its format, and `app::packAs()` makes the bytes. Whoever calls `choosePlace()` with `Offers::AllFormats` has to be able to write all of them.
- Each version of a snip or GIF says what it is: as it was taken, a new one to save, or one only for the clipboard. The last kind never changes where the snip is saved or waits to be.
- `ui/PreviewLayout` has the card twice: at rest and open. The window goes from one to the other when the pointer comes and goes. While that fades, everything lies where it does in the open one, so a button works before it is all there. `hold()` keeps it open for a menu, and Narrator always hears of everything. Windows says nothing when a finger or a pen goes, and leaves the pointer where they were, so the card then looks for itself (`win/PointerOn.h`). It is placed where the open one has room, so it only grows upward.
- `core/SnipMenu` is the one menu of a snip or a GIF, for its card, for "..." on the card and for its pin. Words, order and keys come from there, and `App::doFromMenu()` does what was chosen. The windows for drawing keep to the same order: Pause or Play; Copy, Copy text, Pin, Draw or Edit; Save, Save as, Move to another folder, Open folder; Share, Print, Open with; Delete; what is about the look; Settings; Close. What can't be done is left out, never gray. Keys stand beside a command only where they do that.
- What a menu or a key of a pin does comes after the message to the pin is over, since the pin may go meanwhile.
- `app/Sounds` plays the notification sound that is set in Windows. No sound file belongs in this repository.
- `app/RecorderSide` is where the recorder and the app meet, each in its own words. The app hears `gifStopped()` at once and `gifFinished()` when the file is there. The card never says "Copied" before that, and a GIF that is late never replaces anything newer.
- `capture::Screens` has the one capture of each screen. Whoever wants pictures takes it from there.
- What the editor hands over comes through the link. A `saved` with a place but no stamp says that it had only a part of that file, so the new one never goes over it.
- `app::run()` (`src/app/Program.h`) is what the process does, as the app, the settings window, the GIF editor and so on. The editor goes in there, beside `runSettings()`. The app starts it through `Editors`, which notices one that ends by a fault: any exit code but 0 counts as one.
- A test runs the same code in processes of its own with a `Setup` that has other places.
- Windows' own windows for sharing, printing and "Open with" come from a process of their own (`app/Giving.h`), since each of them needs the one that opened it for as long as it is there. When that process is over, `GivingLife` decides, which is tested without a screen. `givePicture()` starts it for whatever a window shows. It writes a copy for the other program (`files::giveCopy()`), which stays for a day and can't be changed. Never give away one of our own files. The other program could save over it. Each copy has a note in our folder that says how it was written. What doesn't fit its note is the person's own, and nothing of ours may delete it.

### The settings window

`SettingsWindow` (`src/settings/SettingsWindow.h`) builds each page from the table in `PageRows.cpp`. A new setting needs a line in `core/Settings.cpp`, its text, and a row there. A test fails if a setting has no control, or two.

- The recorder can keep the usual GIF page or hand in its own through the door `gifPage`.
- Every change is stored at once with `SettingsStore`, and everyone hears of it from the registry.

### Marks, and the two editors

A snip and a GIF are drawn on with the same marks (`src/marks`): pens, lines, shapes, words, numbers, blur and dimming. `src/editing` is what the GIF editor and the window for drawing on a snip share: tools, keys, settings and places without a window, and in `src/editing/window` the rows, the boxes and the picture with its marks. A new tool or setting goes there, and each editor says in its own tables whether it has it.

- `marks::MarkHand` is what the pointer and the keys do with marks. `marks::MarkLayer` shows what is held, written or chosen, and the picture has everything else.
- Another picture over it is a mark too (`marks::Photo`). `marks::Tool::Photo` is only the name of that kind, since nobody draws one: `editing::addedPicture` makes it, and each window has a door for choosing the file.
- `editing::PictureRoom` is the picture in its place: zoom, moving it, tools, cropping. What the picture is made of is up to its two heirs, `recorder::PictureView` and `draw::SheetView`.

### Drawing on a snip

`draw::DrawWindow` (`src/draw/DrawWindow.h`) is a process of its own, started with the snip's own copy. It has two faces and one drawing below them, so changing between them loses nothing.

- `EasyFace` is like the app for snips that comes with Windows, with Windows' own `InkToolbar`. `ProFace` has all tools in rows at the top, from the same tables as the GIF editor. What both need is in `DrawWindow`, and what only one shows is in its `Face`. `Settings::proDrawing` says which comes first.
- Easy mode is measured, not made up: sizes, colors, keys and motion are those of Windows' own window at 100%, taken in December 2026 from Windows 10 22H2. Change none of them for taste. What differs on purpose: a question before changes are lost, a crop that can be undone, Save without asking for the file each time, "Pro mode" in the menu, and our own words where Windows' would break the rules for text.
- In Easy mode one unit of the sheet is one pixel of the snip, and a `ScrollViewer` zooms. The `InkCanvas` is larger than the snip, so a line can begin beside it. Its places count from `paperCorner()`.
- Windows' font for that window belongs to its app. Use what Segoe MDL2 Assets has, or draw it.
- What the window can't do itself is a door in `DrawWindow::Setup`: choosing a file, Open with, printing, sharing. A door that is left out turns its buttons off.
- New and Open file end in another window, which is a process of its own as well. `draw::NewSnip` asks the app for it and waits, `app::NewSnips` knows who waits for what, and only `App::landNew()` decides where a new snip goes. The old window ends once the next one is up, so nothing is lost if there is none.
- A file that was opened stays the person's: `Known::isOpened` keeps it off the card and out of the recent snips, and our copy of it goes with its window.
- `DrawModel` is what a person does, `Drawing` knows every step and undoes it, `Sheet` is the snip as it is now: marks, crop, border and turns. `DrawLife` decides about saving, copying, pinning and closing. All of it is tested without a window.
- The order in `Sheet::marks` is what lies over what. A blur hides what lies under it.
- A line is Windows' own only while it is drawn (`InkPaper`). `marks::markOf` makes a mark of it and `marks::strokeOf` a stroke again, `SheetPainter` paints it into the picture, and the `InkCanvas` lets go of it a moment later. So nothing of it may be read from the `InkCanvas`.
- In Pro mode the `InkCanvas` is only there with a pen or the highlighter in hand. It keeps the pointer to itself, so the ruler's straight lines and the other tools do without it.
- Ctrl+C always copies the whole snip, also while a mark is chosen. People draw an arrow and press Ctrl+C.
- The eraser takes a blur only in Pro mode and only with a press. In Easy mode nobody could make another one.
- In Easy mode the clipboard follows each change (`DrawLife::renewCopy`). First it asks the app whether this snip is still there, and only then is anything drawn. The file is written on a thread of its own, and only the newest one is handed over.
- `draw/Menus` makes the menus of both modes, in the order of `core/SnipMenu`. Only the "..." of Easy keeps the order of Windows' own.
- What was drawn goes to the app in the same messages as an edited GIF, with `isSnip` set and the moment it was taken as its number.
- Without a file of its own, Save asks with Windows' own window, and Save as always does. The answer is the message's `target`, and the app writes exactly there. Whatever the snip was saved as before stays.
- `core/CropFrame` is the frame for cropping, for the GIF editor as well.

### Hints for someone new

`core/Hints` knows which of them somebody has yet to see, and when one helps. The app stores that beside the settings, in `Hints`. Nothing stored means that the app was there before it had any, and then only the one about folders can still come.

- Setup starts the app with `--installed`, which begins them again. A start by hand opens the settings.
- Each shows once, or a few times if it was gone before anybody could read it. One is done as well once the person does what it is about.
- A hint never takes a click that was meant for something else, never waits for an answer and never delays a snip. The first press, key or drag takes the one below the toolbar away.
- `App` has the card after setup and the first snip's, `ui::PinHint` the line below a pin, and `SnipView` the one below the toolbar, which the app only tells until when a series lasts (`seriesUntil()`).
- What F1 shows (`ui/HelpLayout`) is no hint. It comes only when it is asked for, in every look.

### Pins

`app::Pins` holds a `ui::PinWindow` for each pinned snip or GIF. A `ui::PinFace` brings the picture onto the screen: `StillFace` for a snip, `PlayingFace` for what changes many times a second. `app::ShownGif` plays a GIF there, and on the card, and lets it rest while `SeenWatch` says that nobody sees it. Where it is and how large follows from `core/PinShape`, which is tested without a window. `ui::PinShadow` is a window of its own right below the pin, so that clicks go through it. A closed pin goes to `ui::LeavingPins`, which fades a picture of it. Unlike the rest of our windows a pin is in later snips and recordings, since it is part of what people see.

### The snip view

- `view::SnipScene` is all of its behaviour without a window: toolbar, area, panel, guide lines and keys.
- If it hangs, `KeyListener` says so after three seconds. `app::HandOver` then takes its windows away, lets go of what only one process can have, starts the program again and saves a running recording. `AfterHandOver` is the other end of it.
- `view::Shot` is all screens at one moment. Following them starts with Win+Shift, before S, and the pictures are brought into memory as soon as they are there. So a snip is only cut out of them at the end, and never taken from the screen as it is by then.
- `view::ScreenLayers` is what one screen shows. Windows puts the layers together, and they are only moved. The test lets Windows print them, which works for a cloaked window and while the PC is locked.
- `view::SnipView` brings these together on a thread of its own. Its windows are made at the start and stay there, cloaked. While a menu of it is open the keys go to the menu.
- `app::SnipSide` is between the view, the listener for the keys and the app. An area for a GIF comes out of the same view and goes to `recorder::Recordings`.

## Style

- Whatever Windows wants back has an owner: `Handle`, or `Owned<HMENU, DestroyMenu>` for the rest (`src/win/Handle.h`). A hidden window is made with `makeHiddenWindow()` and gets its messages through `windowProcOf<>`, which lets nothing leave a window procedure. The last steps of a destructor go through `evenIfItFails()` (`src/win/EvenIfItFails.h`) if they can throw, as everything of Windows' controls can.
- Tests on Windows find patience, folders and registry places of their own in `tests/OnWindows.h`.
- Icons are letters of Windows' icon font, and what it doesn't have is drawn. `IconFontTests` looks up every icon that is in the source.
- C++20. Namespace `snip`, the recorder in `snip::recorder`.
- Types, constants and file names in PascalCase, functions and variables in camelCase, private members with a trailing underscore. Include paths start at `src/`.
- Every handle and COM object has an owner that releases it. Exceptions are for failures the caller cannot continue from, and never leave a window procedure, a hook or a COM call.
- Tests are plain programs run by ctest, using `tests/Check.h`. No test framework, nothing downloaded.
- Every target links `snip_options`.

## Rules

- Everything runs on the test PC, and nothing on any other: no builds, no tests, no captures.
- Nothing that presses keys, moves the mouse or touches the clipboard runs on the desktop in use. It runs in Windows Sandbox with clipboard sharing off.
- Do not close, restart or attach to programs you did not start.
- Never assume 60 Hz. Read the display's rate and wait for its frames; state timings in milliseconds and in frames.
- Text a user can see is short, plain and about what they get. No internal names, no error codes on their own, no jokes.
- Capture on the graphics chip that drives the screen.

## Before a commit

`.\Build.ps1` passes with no warnings. New behaviour has a test, or a probe when only a real screen can show it.

Picking up the work: start with `docs/state.md`, then `docs/stage0.md` for what was measured.
