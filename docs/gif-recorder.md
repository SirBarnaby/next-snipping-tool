# GIF recorder: design

A mode of the snipping tool, opened with Win+Shift+G or the toolbar's record button. It records a part of the screen to a GIF, lets the person fix the frames, and hands the result over exactly like a snip.

It should be a better GIF recorder than GifCam, whose best ideas it keeps, and look like a part of Windows 10.

## What GifCam does, and where we can beat it

Checked on 2026-12-22 against a [2017 tutorial](https://o7planning.org/11639/create-and-edit-animations-with-gifcam), a [2014 review](https://betanews.com/article/gifcam-records-screen-activity-as-an-animated-gif/), a [user thread](https://polycount.com/discussion/comment/2528985) and the [change history](https://www.snapfiles.com/apphistory/gifcam_history.html).

The green is not a chroma key. It marks pixels that did not change since the frame before. In the file they are transparent, so they cost almost nothing, and the editor paints them green so the person can see what each frame really holds. The person can also paint green by hand, which freezes that part of the picture. Frames that did not change at all are not stored; the frame before is shown for longer.

| GifCam | Ours |
|---|---|
| Unchanged pixels are transparent | Same, and the packer picks transparent or the real color per pixel, whichever packs smaller |
| Color modes to choose from: Quantize, 256 colors, Grayscale, Monochrome | The same ones, and the one that it starts with is exact for most screen content. Besides them the number of colors, three ways of dithering, brightness, contrast, saturation and hue |
| Saves as a GIF or an AVI | A GIF or an MP4, with all the colors that were recorded |
| Three frame rates, and the time of a single frame | Any frame rate and any speed, also afterwards, besides the time of each frame |
| Text on a frame | Text, a pen, a highlighter, lines, arrows, boxes, circles and numbers, on any frames, and each can be changed later |
| A menu with a right click on a frame | The same, and every command has a button and most have a key too |
| Saves after recording; reported to lock up while saving | Packs while recording, on background threads |
| A window that has to be placed over the area | The same region picker as a snip, with crosshair and panel |
| Unwanted green confused people in the forum thread | Green is off until asked for, and is never in the file |
| Pointer is on or off before recording | Pointer is kept apart from the picture and can be switched afterwards |

gifski is the quality reference for photo-like clips. It is AGPL, so it is used only as a program to compare against. None of its code is read or copied.

The words are in `src/text/English.inc`.

## Recording, as the person sees it

1. Win+Shift+G. The same overlay as for a snip, with the record button selected.
2. Drag a region or click a window. The overlay goes away, a thin accent line stays around the area, and recording starts on release. There is no countdown. A window click records that place on the screen; it doesn't follow the window.
3. A small bar sits just outside the area, with everything in one row: the time, the size so far, frames in the last second and frames so far, then the arrows that move the area, Pause, Stop and Cancel. Neither the line nor the bar is in the GIF, and neither ever takes the keyboard.
4. Win+Shift+G again, Stop on the bar, or Stop in the tray menu. The preview card appears with the GIF. It is copied and, if a folder is chosen, saved.
5. Edit on the preview opens the frame editor.

If the area fills the screen there is no line, and the bar goes away after two seconds.

The area can be moved while it records or is paused, by the arrows in the bar and by the line around it. What is recorded goes with it, from the next picture of the screen on, and so does the bar. It keeps its size and stops at the edge of the screen. If the pointer goes on to another screen, the area goes there too, unless it has no room there or would fill all of it. Then it waits at the edge of its own, with its line and its bar, and the recording goes on.

The bar goes by itself if it is dragged by anything on it that isn't a button, for example when it lies over a maximized window. It stays whole on its screen, beside the taskbar, and where it was dropped until the recording ends, unless the area is moved. An area that fills the screen has nowhere to go, so the bar has no arrows then.

Rules:

- Every key goes to the recorded app, also Esc. Only the app's own shortcuts are taken. The tray menu has Stop, Pause and Cancel, so the keyboard reaches them.
- Only Cancel throws a recording away, and the card that says "Recording canceled" has Undo, which finishes it as Stop would. Anything else that ends a recording (sleep, lock, screen change, full disk, a crash) counts as Stop, and the preview says why. If it ended while the PC was locked or asleep, the card appears once the person is back, and its 10 seconds start then.
- While Windows asks for an administrator the screen shows something else. Nothing of that gets into the GIF: the frame before it shows for longer, and the recording goes on afterwards.
- If the PC goes to sleep while the GIF is still being finished, finishing goes on after it wakes, and nothing is lost.
- A recording keeps the display and the PC awake while it runs, not while it is paused. An admin prompt doesn't end it: the last picture stays until frames come again.
- The GIF ends at the moment Stop is pressed, not when the click is over.
- The folder in force at Stop is used. The chosen folder is touched only then: a temporary name first, then a rename.
- The GIF is copied once it is finished, as a file, for copying and never for moving, unless something else was copied since Stop. A GIF that finishes late never replaces a newer snip on the card either. If saving is off, it gets its own card after that one closes: "GIF ready", with Copy, Save to the last used folder and Edit. Edit is there as long as Draw is, which can be left out in the settings.
- Win+Shift+S works while a recording runs. The dimmed screen, toolbar and preview stay out of the GIF; pins are in it.
- Windows has each frame of the file as soon as it is packed, so a crash of the app loses nothing before it. At the next start the recording is saved if a folder is chosen; otherwise the preview offers Save. It isn't copied, because the clipboard may hold something newer. Edit opens the file itself, see below.
- If the GIF isn't ready one second after Stop, the preview says so until it is.
- While paused nothing is recorded, so the bar comes back in a full-screen recording and stays until Resume.
- A screen that is turned, such as an upright one, is recorded as people see it. That is tested with pictures handed over the way Windows does it, and on GitHub's machine with a second screen that Windows itself turns. Upside down, its pictures come the fast way. Upright, Windows hands out none for that screen, and they come the old way. Nobody has tried it with a screen that stands on a desk yet.
- A window that doesn't allow recording comes out black. The bar says so when it happens, and comes back for it in a full-screen recording.
- The name is `Recording 2026-12-22 211529.gif`, with the time of Stop. A second recording in the same second ends in _2, as in `Recording 2026-12-22 211529_2.gif`, because " (2)" sorts before the first one in Explorer.

### Files

While it is made, a recording lies in the folder `Recordings` in the app's own folder under `%LOCALAPPDATA%`. Not in the folder for temporary files, because Windows may clean that up before the next start.

- `{...}.unfinished.gif`, with a new number each time, is the GIF. Once it is finished, it gets its real name. One that is there when the app starts was left by a crash: `gif::finishGif` cuts it after its last whole frame and adds the end.
- `{...}`, without an ending, holds the pictures. Windows deletes it with the last program that uses it, also after a crash of the app. After a power cut it stays, so the app deletes it when it starts.
- `leftBehindIn` does both: it finds the unfinished GIFs and deletes the pictures, except those of a recording that is still running.
- From Cancel on, Windows is told to delete the GIF as soon as the app is gone, whatever ends it. Undo takes that back. When the card with Undo goes, the GIF is deleted by that name, which nobody else uses.
- When a recording has been saved or thrown away, nothing of it is left in the folder.

### If the app gets stuck

The app starts itself again when the snip view hasn't answered for three seconds. A recording that runs, and those whose GIF is still being finished, are ended first with `Recordings::rescue`. It needs nothing from the thread that is stuck, takes at most the time it is given, and says whether the GIFs are whole. The next start finds them as after a crash, and finishes any that isn't.

### Between the app and the recorder

The app has one `Recordings`, on its main thread. It keeps the recordings by number and tells the app what happens to them. All of that comes through `App::later`, so never in the middle of a call.

| The app calls | When |
|---|---|
| `stop`, and `start` if that says no | Win+Shift+G. `start` comes once the area is chosen |
| `trayLines`, `trayChosen` | For the tray menu, which asks again after `changed` |
| `undoCancel`, `forgetCanceled` | Undo on the card, and when that card goes |
| `openEditor`, `canEdit` | Edit on the card or a pin |
| `takeEdited` | When the editor hands over a new GIF, and what comes back once that is safe |
| `release`, `keep` | When nothing needs the recording any more, not even the recent snips, and when a card does again |
| `bytesOf`, `freeBytes` | To decide which recordings stay for the recent snips |
| `findLeftBehind` | Once at the start |
| `finishAll`, `finishWithin` | Exit, and when Windows ends |
| `rescue` | The watchdog, on a thread of its own |

| The app is asked | For |
|---|---|
| `screenOf` | The screen that all of an area is on, when the person drags the recorded area there. If there is none, everything stays where it was and the recording goes on |

| The app hears | What it means |
|---|---|
| `stopped`, then `finished` or `failed` | It is over, with a picture for the card and the reason; then the file is ready, or there is none |
| `canceled` | It waits for Undo |
| `failed` alone | It couldn't start, or nothing was recorded |
| `barMoved` | Where the bar is, so that the card leaves it free. An empty place means that it is gone or can't be seen |
| `found` | A crash left this GIF. Its recorded pictures are gone |

- `finished` hands over a file that nobody has open, still under its unfinished name. From then on it is the app's.
- If the GIF couldn't be written to its end, as on a full disk, what there is of it is finished and handed over.
- After `undoCancel`, `forgetCanceled` does nothing, because the card goes in both cases.
- A recording that was released stays as long as its editor is open.

## Settings page: GIF

| Setting | Choices | Starts as | Stored as |
|---|---|---|---|
| Show pointer | on, off | on | `GifPointer` |
| Frames per second | 5, 10, 20, 25, 33, 50 | 20 | `GifFramesPerSecond` |
| Updates per second, of the numbers on the bar | 1, 2, 5, 10 | 1 | `GifUpdatesPerSecond` |

These frame rates are the ones a GIF can store evenly. An unknown stored value means the starting one, and is left as it is. Colors, dithering and repeating are chosen in the editor, for the GIF that is open.

The page is the app's own, in the settings window, and the recorder needs none besides it. A change reaches the running app at once and counts from the next recording.

## Frame editor

One window in the look of a Windows 10 app, in the app color mode, with Windows' own controls from the same host as the settings window. Loaded only when it opens. It is a tool for people who edit a lot: small buttons, close together, and everything in sight.

From top to bottom:

- The commands, with an icon each. The words beside some of them go when the window is narrow.
- What the tool in use offers: the zoom, the crop area in numbers, the size of the brush, the color, and how words, lines and shapes look.
- The tools at the left: Choose, Move the picture, Zoom, Pick a color, Crop, Freeze, Blur and Fill, and below them the ones that draw: Text, Pen, Highlighter, Arrow, Box, Circle, Line and Numbers.
- The picture, at its real size, or fitted when larger. Ctrl and the wheel zoom, up to 800%. The middle button moves it with any tool.
- The settings at the right, in four groups that fold: Time, Size, Colors, Picture. A slider is there for a quick try and a box for the exact number. Dragging a slider is one step to undo.
- Play and step, where the GIF is, and how large the frames below are.
- The frames, with the time and the size of each. A bar shows at a glance which ones are large.
- The finished GIF in numbers, and at the right the place and the color under the pointer.

What it can do:

- Trim both ends by dragging.
- Cut, copy, paste, duplicate, reverse, delete, delete every other frame, all before or all after, or those in which nothing changes. Play back and forth.
- The frame rate, the speed, how long a frame shows, and how often the GIF plays. No frame may show for less than 2 hundredths, because browsers then show it for 10, so at a high speed some go. Times are rounded from the start of the GIF, so nothing drifts.
- The size in pixels or percent, up to four times what was recorded, with soft or sharp pixels.
- The colors: a table for each frame, one for all, a fixed one, grayscale, or black and white. The picture always shows what the GIF will look like.
- One frame can be saved as a picture, and the color under the pointer copied.
- A right click opens a menu with the same commands and their keys, on a frame and on the picture. The keys are all in one table (`EditorKeys`).
- Pointer on or off.
- Show changes: unchanged parts are painted green, as in GifCam. Turned on at the first frame it goes on to the second, because everything in the first one is new. Back there, the words over the picture say so.
- Frames are chosen as files are in File Explorer: a click, Shift for all up to there, Ctrl for single ones. Every edit counts for all that are chosen, but see Freeze.
- Freeze: paint over a part, and it stays still. Useful for a blinking clock or a message that popped up. With one frame chosen, as when the editor opens, that is meant for the whole GIF, and what stays is the picture that shows. With several chosen it is for those, they keep the picture from before them, and a box beside the brush says how many they are and turns that off. Each stroke counts as soon as the button is let go, and can be undone.
- Blur: drag over a part, and nobody can find out any more what was there. The line around it while dragging is white, the accent color and black, so it shows on any picture. It has the name and the look of the blur in snips, and counts for the same frames as Freeze. See below.
- Crop shows the whole picture with a frame around the part that stays, and ends with Crop or Cancel. The arrow keys move the frame, with Shift they resize it, as in the region picker.
- Fill: drag over a part, and it gets a plain color. Whatever was there is as gone as with Blur.
- Words, lines and shapes, on the picture. See below.
- Undo and redo for everything.
- The keys are for the frames wherever somebody has clicked, also on the picture or beside the buttons. Only while something is typed they are for the box. F6 goes from one part of the window to the next, and Esc back to Choose.
- Edit goes on where the person left off: the GIF opens as it was last saved, and one Undo brings back all that was recorded. Nothing that was cut is lost while the recording is kept. What was hidden with Blur is the exception.
- The size of the finished GIF, always visible. While it is worked out again, the old number stays in gray.
- Copy GIF, Save, Save as. Save writes over the file from before, if that is still the same one. A GIF without a file gets its place in Windows' own window, as with Save as.
- Save as also offers an MP4, for places that take no GIF or where it would be too large. It is written in the background and is one more file beside the GIF: that stays as it was, saved or not. Whoever closes the window meanwhile gets the video all the same, and if it can't be written the window comes back and says why.
- Closing with changes that aren't saved asks first, with Save, Don't save and Cancel. With Save the window goes at once, and the process ends when the app has the new GIF. If it can't be written, the app's card says why and offers Edit, which brings the window back with all changes. If the app can't be reached, the window comes back by itself.
- If Windows shuts down while the window is open with changes that aren't saved, Windows says so and waits, and the window asks as when it is closed. It stays in view until the app has the new GIF, because Windows waits for no program without a window. If the person shuts down anyway, or the battery is about to run out, nothing asks: the GIF from before stays as it was.
- An editor whose window is closed holds nothing up. A new GIF that is finished but not taken yet is found at the next start.
- The process ends only once the app has said what became of the new GIF, or has had three seconds to say that it had no room for it. Then the changes are still there, and the app's card leads back to them.

### Videos

`src/recorder/video` writes a clip as an MP4 with Windows' own encoder for H.264, so nothing has to come with the app.

- Each frame has its own time in the file, as in the GIF. One that shows for long comes again each second, so that players can jump to its middle.
- It has all the colors that were recorded, since an MP4 has no color table. Brightness, contrast, saturation, hue, gray and black and white are as in the GIF.
- H.264 wants an even width and height. A last column or row that is missing is a copy of the one before it. What is larger than 4096 by 2304 becomes smaller, and something tiny larger, because Windows' encoder takes nothing else.
- It can't be seen through and plays once. Whether it plays again is up to the player.
- Editions of Windows without the parts for videos still start the app, since they are loaded only when they are needed. There Save as offers only a GIF.
- The video is written beside its place under another name and moved there once it is whole.

### Marks

What somebody draws or writes on the picture is a mark, and stays one: it can be chosen, moved, resized, changed and deleted at any time, also when the GIF is edited again. `src/marks` knows what marks are and what a person does with them, and nothing of GIFs, so that snips can use it too.

- A mark is one thing in all frames that show it. It counts for the same frames as Freeze: for all of them with one frame chosen, and otherwise for those that are chosen. The menu of a mark changes that later.
- What was just made is chosen. Its color, thickness, size, opacity and corners can be changed at once, and the same tool moves and resizes it. The next one gets the same look.
- With Choose, a click takes the mark that lies on top, Shift and Ctrl take several, and a click beside them lets go. Two clicks on words change them. A right click opens the menu of the mark on top, whatever the tool is.
- A mark can begin beside the picture and come in from there, and one that reaches out of it can be taken there. What would lie outside altogether, or has no length, isn't made. Words begin in the picture. The arrow keys and copies always leave a part of a mark in it.
- "Add a picture" puts another picture over it, such as a logo, in the middle and no larger than there is room for. Its corners keep the proportions, its sides and Shift don't, and it has an opacity. The mark keeps the picture itself, so it can get larger again. Of a photo only as many pixels are kept as it takes to cover the GIF (`editing/AddedPicture`).
- When several are chosen, a new color changes only their colors, and a new thickness only that.
- While one is chosen, Cut, Copy, Paste, Duplicate and Delete are for it and not for the frames, unless somebody is in the strip. A mark that is pasted into another frame shows there.
- What is being drawn, dragged or written is made of Windows' own shapes and its text box, so it follows the pointer at once. Then it is painted into the picture, once for all frames, with Windows' ink and fonts (`MarkPainter`), and that is what gets into the GIF.
- Marks lie over everything else, also over what is hidden with Blur. The pointer is below them.
- They lie on the recorded picture, so the crop and the size of the GIF can change afterwards.

### Blur

Nothing under it may have any influence on the GIF: not on its colors, not on its size, not on its frames or their times. Two recordings that differ only there give the same file to the byte, and a test holds that (`HidingTests`).

- The part shows one picture in all frames meant. It is made once, from the frame that shows, out of the colors around the part and nothing in it. Only what lies inside the crop is looked at.
- A pointer that touches the part goes from that frame, so its way over what is hidden can't be followed. "Show pointer" doesn't bring it back there.
- Frames that differed only under the blur become one that shows for as long as all of them. Otherwise the times would tell, for example, how fast somebody typed.
- Undo takes it back while the editor is open. Once the GIF is saved and the editor closed, nothing of what was hidden is kept: the recorded frames go, and Edit opens the GIF from its own file. Copies of ours from before go too, behind the clipboard as soon as something else is there, and the card, a pin and the recent snips show the new GIF.
- A save that failed keeps everything, and so does a copy for the clipboard. Saving once more without the blur makes it a recording like any other again.
- What isn't ours stays: a file that somebody has put elsewhere, or that another program had open while the GIF was saved, and what a clipboard history has noted.

### How long the recording is kept

The unedited frames are kept as long as the preview card, a pin or the editor needs them. After that they stay for as long as the GIF can come back from the recent snips, so that Edit is there again: for a day, and while it is among the 20 newest that the app remembers. Each one holds up to three handles, whatever its size. All of these together take 1 GB at most, and the oldest go first (`core/KeptRecordings`). With less than 5 GB free on the drive none are kept, and with "Keep copied snips for a day" off only those whose GIF is saved. One that is deleted goes at once, and with the app all of them go.

A GIF whose unedited frames are gone opens from its own file, for example after a restart. The editor's process reads it, so the app never waits. The window shows the first frame as soon as it is there, and after a second it says "Opening the GIF". What is different then:

- There is no "Show pointer", because the pointer is a part of the pictures, and Undo goes back to the GIF as it was opened.
- Nothing that wasn't changed is written again: a GIF that has no folder yet is saved as it is, byte for byte. Saving after an edit loses nothing either, but for the frame after a cut, which can have more colors than a table holds.
- If the file breaks off, what could be read is edited. The new GIF then gets a name of its own beside it and never replaces the file.
- A GIF that can't be read has no Edit.

| Key | What it does |
|---|---|
| Left, Right, Home, End | Another frame; with Shift, all up to there |
| Space | Play, pause |
| Delete, Ctrl+Z, Ctrl+Y, Ctrl+A | As everywhere |
| Ctrl+S, Ctrl+Shift+S | Save, Save as |
| Ctrl+C | Copies the whole GIF, in the strip the chosen frames, and with Choose the mark that is chosen |
| Ctrl+X, Ctrl+V, Ctrl+D | Cut, paste, duplicate: frames, or marks |
| Ctrl+Backspace, Ctrl+Delete | Delete all frames before, or after |
| V, H, Z, I, C, F, B, G | Choose, move the picture, zoom, pick a color, crop, freeze, blur, fill |
| T, P, M, L, A, R, O, N | Text, pen, highlighter, line, arrow, box, circle, numbers |
| Tab in the picture | From one mark to the next. The arrow keys move it by a pixel, with Shift by 10, and Enter changes its words |
| Ctrl+Plus, Ctrl+Minus, Ctrl+0, Ctrl+1 | Closer, further away, all of it, real size |
| D | Types how long the frame shows |
| F6 | The next part of the window |
| Enter, Esc | Crop, Cancel while cropping. Esc also lets go of a mark, and then goes back to Choose |
| Enter, Esc while typing a time | Take it, or put the old one back. The keys are for the frames again after both |
| Arrow keys while cropping | Move the frame; with Shift, its lower right corner |
| Tab from a frame in the strip | To the end of the GIF, Shift+Tab to its start. The arrow keys move that end, Enter or Tab lets it count, Esc takes it back |

### A process of its own

The editor is Snipping.exe, started with `--edit`, the number of the recording and two handles. So the memory of Windows' controls is given back when it ends, and a fault in it can't touch the snips.

- The app calls `openEditor()`. The new process gets two handles and nothing else that the app has open: the file with the pictures, which it can only read, and a list of the frames. The pictures aren't copied, and the file is gone once the last of both processes is.
- With each GIF that is to be saved the editor offers two handles of its own: its list, and its file with the pictures that Freeze and Blur have made. The app takes copies while the editor waits for the answer, and keeps them once the new GIF is safe. The next editor gets them too. So the app never has a GIF without the edits that belong to it, or the other way around, however an editor ends. A copy for the clipboard offers nothing.
- The app never looks into such a list. The next editor checks it like any other, and copies the pictures it still needs into its own file, so there are never more than two files.
- There is one editor for each recording. Edit a second time brings it to the front, also when the first one was still starting.
- Nothing is written before the first change. After that the new GIF is made in the background, so its real size shows and saving takes no time.
- An editor that is ended from outside leaves no half GIF behind. One that was finished and is still to be saved is found by the next start of the app.

### How it is built

`EditorModel` knows and does everything that has to do with the clip, and `EditorLife` when the window hides, comes back and ends. Neither knows the window. `EditorWindow` shows what they say, all of it after each change, so no two parts can say different things. The large picture and the small ones are each made by a `PictureMaker` on a thread of its own. The strip is a list of Windows' own, and only what is in view, and one view to both sides, has a picture.

What was begun counts: a time that was typed, an end that was moved or a crop frame that shows are part of the GIF when it is saved, copied or closed, also without Enter.

Measured on the test PC with 3,000 frames of 1920x1080, unseen:

| What | Time |
|---|---|
| Window with its first picture | 0.2 to 0.3 s |
| Strip with all pictures in view | 0.2 to 0.4 s |
| Thread of the window busy, for a step, a deleted frame or Undo | 1 ms, at most 5 ms |
| Strip filled again after a jump | 0.04 s |
| Freezing a clock in all frames | 3 ms |
| Freezing a wide line in all frames | 21 ms |
| Freezing a wide line in 300 frames of a video, where every tile is new | 0.6 s |
| Large picture of a 4K frame where every tile is new | 53 ms, so such a clip plays with about 20 frames a second |

The editor takes 54 MB, and 58 MB after a while of editing. A step that can be undone costs little, because all of them share what is the same: 50 strokes across all 3,000 frames take 35 MB together and 7 ms each. If every tile of every frame is new, as in a video, it is about 3 KB for each frame and stroke; the painted tiles themselves go into the file.

`EditGif` in `probes/` measures this and lists everything in the window as Narrator finds it. It also has the window draw itself in every state, light and dark, while the PC is unlocked and its display is on.

### To look at on the screen

Everything here works in tests without a screen. These are the things that only eyes, ears and a hand can judge, in the order in which to go through them. "Unsure" means that a review expected a problem.

The pictures that `EditGif` makes are looked at after each larger change, in light and dark. They leave out the title bar, the pointer, movement and true scaling, since 150% is only the same window drawn larger.

1. The window as it opens: 1136 by 788 with title, commands, picture, times and strip, whole on the screen. High contrast, and a change between light and dark while it is open. No black edges while it is made larger (unsure).
2. The commands with the mouse over them, and where the lists, the menu and the tooltips open.
3. The picture at its real size and fitted, sharp at 100%, 125%, 150% and 200%.
4. The strip: scrolling with the wheel, a touchpad and a finger, the pictures that come in, and a selection with Shift and Ctrl.
5. Playing: even, and the mark that goes along in the strip. Then minimized and back.
6. Trimming with the mouse at both ends (unsure): the pointer over a handle, letting go, Esc while holding it, and the way to the far end of a long clip.
7. Cropping: grips, pointers at sides and corners, the dimmed part, arrow keys. The pointer is an arrow again after Enter.
8. Freezing: the round brush under the pointer, a quick stroke, and the moment when it is let go. Blur: the frame while dragging, from beside the picture too, and the pointer, which is a cross as long as the tool is in use.
9. Marks: a pen, with its pressure if there is one, a line that follows the mouse without a gap, letting go without a flicker, and words that stay where they were written. The handles at 150% and with a finger.
10. The boxes on the right: no X inside, up and down arrow keys (unsure), holding Longer, and a click on another frame while something is typed.
11. "Finishing the GIF" and "Copied" over the picture, an error row, and the question at closing, also answered with a very quick Enter.
12. The keyboard alone: Tab through everything, the line around what has the focus, and Tab from the strip to its ends.
13. Narrator through all of it. Whether it says "6 of 8" twice in the strip, and whether it reads the whole question at closing (both unsure).
14. Windows' text size at 150% and 225%, changed while the window is open. Opened with it, `EditorWindowTests` checks that every word is there as a whole, and `EditGif` draws it.
15. The editor from the card: Edit, Edit again while it is open, closing with Save, and a full disk.

## Native look

- The line around the area is drawn outside it, 1 pixel wide at 100% scaling, 2 at 200%, 3 at 300%, in the accent color, with an edge of 1 pixel on both sides: white inside, black outside. Nothing is dimmed there, so one edge alone could vanish. It is the app's shared part (`doubleOutlineAround` in `src/theme/AccentLine.h`), not our own drawing.
- The bar is 32 pixels high, with text of 14 pixels and buttons of 32 by 32, in the scaling of the screen it is on. It sits 8 pixels below the area, aligned to its right side, or above or in the area when there is no room. While somebody drags the area, it stays on its side, also where it then lies over the area, and looks for the better one when that is let go. Once it was dragged by itself, the buttons stay where they are, whatever the bar has to say. The bar and the line follow when Windows' scaling changes, and when the area comes to a screen with another one.
- The pointer turns into the cross with four arrows wherever the area can be dragged. Over the rest of the bar it is the usual one, as over the title bar of a window.
- The mouse pointer isn't recorded either while it is on the bar or the line, or drags one of them. The bar and the line stay out of the recording through the app's shared helper. They are layered windows, or DirectComposition windows that stay shown and are only cloaked. They are never hidden with `SW_HIDE`: measured on the test PC, an ordinary window leaves a black area after that, also when it is marked with `WDA_EXCLUDEFROMCAPTURE` again each time it is shown. See [stage0.md](stage0.md).
- Nothing in the bar moves while its numbers grow or when it is paused: "Paused" takes the place of the frames in the last second. Only at 100 minutes and at 10,000 frames it gets wider once, on the side away from the buttons. On a screen too narrow for all of it, which takes very large text, the frames so far are left out.
- The numbers change once a second, or up to 10 times if the person wants that. Windows that don't allow recording are looked for once a second all the same.
- The line is four thin windows. One window over the whole area would lie on what is recorded, and games and videos could run slower under it. Not measured yet.
- In a full-screen recording the bar goes after 2 seconds, but not under the pointer. It comes back while paused, and for 5 seconds when a window doesn't allow recording.
- The bar follows the color mode for apps, as Windows' own snip bar does (measured on the test PC) and the app's toolbar too. So do the editor and the settings page. The line has only the accent color, with its two edges.
- High contrast: system colors only, no shadows.
- Paused is said in words and by the Resume button, never by color alone.
- Narrator says "Recording started", "Paused" and "Saved to Client work". The running time is never read out. The frame strip is one Tab stop with arrow keys, and a frame is called "Frame 6 of 8, 0.90 seconds".
- With Windows animations off nothing moves on its own, and the GIF in the preview stands still until it is played.
- Still to be done: the bar beside Windows' own Capture Status, and the editor beside Photos.

## Parts

Portable, no Windows headers, tested anywhere:

| File in `src/recorder/` | Job |
|---|---|
| `FrameClock` | Turns "the screen changed at time t" into GIF frames and delays |
| `BarLayout`, `LineLayout` | Where everything in the bar goes, where the bar goes on the screen, and the line around the area |
| `BarControl` | When the bar shows and hides, and when it wakes next |
| `RecordingControl` | Decides what belongs into a recording and when it ends, from nothing but times |
| `Recorder` | Reads the pictures on a thread of its own and hands them to the pipeline |
| `PointerTracker` | Where the pointer is in the recorded area, and what it looks like |
| `RecordingPipeline` | Takes captured frames, keeps them and writes the GIF, on two threads of its own |
| `Tiles` | How a picture is cut into tiles, and what has changed of it |
| `PictureStore`, `TileLists`, `PixelPacker` | Keeps pictures without loss, as tiles that frames share |
| `Area`, `Color`, `Hundredths` | A part of a picture, a color and GIF's unit of time, shared by all of these |
| `Clip`, `EditHistory` | The frames as edited so far: which picture, how long, where the pointer is, crop and size. Undo and redo |
| `Mask`, `Pointer` | The area painted with Freeze or hidden with Blur, and what the pointer looks like. What a blur looks like is the app's `core/Blur` |
| `FrameRenderer`, `Resizer` | A frame as it goes into the GIF: cropped, with pointer, resized |
| `ClipWriter` | Writes an edited clip as a GIF, and can be told to stop |
| `editor/EditorModel`, `editor/Player`, `editor/EditorTools` | What the frame editor knows and does. Dragging the crop frame is the app's `core/CropFrame` |
| `editor/MarkDesk` | Marks in a GIF: on which frames, in which look, and what the commands do with them |
| `marks/Mark`, `Grip`, `MarkHand` | What a mark is, where it can be taken hold of, and what a person does with it |
| `marks/MarkPicture`, `MarkPainter`, `MarkLayer` | How a mark lies over a picture; paints it with Windows' ink and fonts; shows it while it is made or changed |
| `editor/EditorKeys`, `editor/FrameSizes` | All keys in one table; how much of the file each frame takes |
| `editor/EditorLife`, `editor/SaveDesk`, `editor/FinishedGif` | When its window hides, comes back and ends; brings finished GIFs to the app; the GIF of the clip as it is now |
| `editor/HandOver` | A recording as a list of bytes, for the editor's process |
| `editor/GifClip` | A finished GIF as a clip again. Windows only, because Windows' decoder reads it |
| `editor/PictureMaker`, `editor/Places`, `editor/EditorWords` | Pictures for the window, where the frames are, and what it says about them |
| `gif/GifEncoder` | Takes frames one at a time and writes the file while they are encoded on `gif/EncodingThreads` |
| `gif/FrameEncoder` | One frame: chooses the color table, paints, packs |
| `gif/FramePainter` | What to write for each pixel: unchanged, a color, dithering, and how far the packer may stray |
| `gif/ColorTable`, `ColorReducer`, `NearestColors`, `ColorCounter` | At most 255 colors for a set of pixels, exact when they fit |
| `gif/LzwPacker` | GIF's compression, with a choice of values per pixel |
| `gif/GifFormat` | The bytes of the file format |
| `gif/GifRepair` | Finishes a GIF that was cut off |

Windows only:

| File in `src/recorder/` | Job |
|---|---|
| `RecordingFiles` | The GIF on disk, written as each frame is ready, and the temporary file behind `PictureStore` |
| `RecordingSession` | One recording of the screen: follows the shared capture, keeps the PC awake, and tells the app how it goes |
| `Recordings` | All recordings of the app: starts, stops and finishes them, opens their editors and forgets them |
| `PlayingGif`, `gif/GifFrames` | Plays a finished GIF on the card or a pin; reads its frames with Windows' own decoder, one at a time |
| `ScreenFollower` | Turns what the capture says about the screen into looks at the recorded area |
| `NoticeWindow`, `SleepClock`, `KeepAwake` | Hears about locks, sleep and screen changes; knows how long the PC slept; keeps it awake |
| `RecorderBar` | The bar and the line around the area, as windows |
| `BarPaint` | Draws the bar with the app's canvas. Narrator hears what is in it from the app's `ui/WindowAutomation` |
| `ForbiddenWindows` | Finds a window in the area that doesn't allow recording |
| `editor/SharedRecording`, `editor/AppLink` | Hands a recording to the editor's process, and what that makes of it back; the editor's talk with the app |
| `editor/window/RunEditor` | The editor as a process, from its start to its end |
| `editor/window/OpeningWindow` | Its window while a GIF is read from its own file |
| `editor/window/EditorWindow`, `PictureView`, `FrameStrip` | The window, the large picture and the strip, made of Windows' own controls |
| `editor/window/GifOptions`, `FrameMenu` | The settings of the GIF at the right, and the menu of a frame |
| `editor/window/Markup`, `Icons` | What only this window has, from a few tables, and its icons |

What the window for drawing on a snip has too is in `src/editing/`:

| File in `src/editing/` | Job |
|---|---|
| `Tools`, `Keys`, `Settings` | What there is in both editors, with names, help, keys and limits |
| `Model`, `Framing`, `Places`, `Sizes`, `MarkLooks` | What the shared parts of a window ask an editor; crop, size and border; where the picture is; the settings for them and for marks |
| `AddedPicture` | Another picture as a mark: how large it comes, and how much of it is kept |
| `Magnified` | A part of a picture with every pixel as a square |
| `window/PictureRoom` | The picture in its place: zoom, moving it, the tools, the frame for cropping |
| `window/Rows`, `ToolOptions`, `SettingBoxes`, `ColorBox`, `CommandButtons` | The rows and how they fold; the tools with what each offers; boxes, sliders and lists; the colors; the buttons |
| `window/Markup`, `Icons`, `Dense`, `Common` | What both windows are made of; their icons; Windows' controls made small; what all parts do in the same way |

Capture, region picker, toolbar, preview, folders, clipboard, settings window, tray and all text come from the app. The recorder adds its lines to the shared text file and its page to the settings window.

## Time

GIF stores delays in hundredths of a second. Browsers play a delay of 2 or more as written and slow 0 and 1 down to a tenth of a second ([Mozilla](https://bugzilla.mozilla.org/show_bug.cgi?id=386269), [test from 2022](https://gigazine.net/gsc_news/en/20220222-fastest-gif-animation)). So 50 frames a second is the ceiling, and no delay below 2 is ever written.

`FrameClock` works on a fixed grid of whole steps and takes what was on screen at each of them. If nothing changed between two grid times there is no new frame and the last one shows for longer. The screen's own rate is never used, so 60 Hz and 1000 Hz screens give the same GIF. Below 100 Hz the moment the picture appeared is used as its time instead of the grid, because the grid and the screen would beat against each other and movement would stutter.

## The recording in memory

Windows hands out the picture of a turned screen as if it weren't turned, and names the changed areas like that too. Only the pointer's place is as people see it. The capture turns both once, on the graphics chip, so nobody after it has to know. Snips and recordings both take it like that.

There are screens of which Windows never hands out a picture that way, but takes the duplication back each time. After the second time the capture reads that screen with GDI, up to 50 times a second, and compares each picture with the one before. That costs the processor more and may not keep up with a video, but snips and recordings work there too. A duplication is tried again every 3.2 seconds.

The capture says where the screen differs from the picture before. If Windows names no place, that is everywhere. Only the tiles that this touches are read from the graphics chip, compared and stored. If a frame is left out, what it had changed goes to the next one.

A frame is a grid of 64 by 64 pixel tiles. A tile that did not change is shared with the frame before, so a still screen costs nothing and deleting a frame never damages its neighbors, which it does in tools that store only differences. Tiles never change once stored, so undo keeps a list of frames, not pictures.

Tiles are packed without loss as they come in, in the manner of [QOI](https://qoiformat.org), and equal tiles are kept once. They go to a temporary file that is mapped into memory and marked as temporary: Windows keeps it in memory while there is room, moves it to the disk when other programs need the memory, and deletes it when the app ends, also after a crash.

Which tiles make up a picture is a list too, and for thousands of frames those lists would be the larger part of what an edit costs. They are cut into parts of 32 tiles, and equal parts are kept once, for all frames and all steps of Undo.

An edit makes a small list of frames that point to the same pictures, and undo goes back to the list before. Only Freeze and Blur make new pictures, and of those only the tiles that were painted on. The pointer is drawn when a frame is shown or written, so it can still be turned off.

The encoder reads frames from this store. When it falls behind, the recording goes on and nothing is lost; the GIF is finished a moment after Stop. When eight frames already wait to be stored, a new one takes the place of the newest of them, so the last thing on the screen is always in the GIF.

## Threads

| Thread | Priority | Job |
|---|---|---|
| The capture's | Highest | Notes the look and wakes the reader. The capture holds its lock meanwhile, so nothing is read here |
| Reader | Above normal | Brings the recorded area into memory and hands it on. Only this thread tells the pipeline that nothing more comes |
| Storing | Above normal | Packs the pictures. A picture that finds no room is lost |
| Writing, encoding | Below normal, and normal from Stop on | The GIF can wait until somebody waits for it |
| The app's | | Makes the session and gets its reports, one at a time, through a window that nobody sees. It may let go of the session in one |

The first three are soon done each time. If they had to wait for a program that keeps every core busy, the GIF would have gaps.

After Stop the priority matters too: while other programs keep every core busy, Windows hardly ever runs a thread that steps back. A clip of 18 frames took 33 seconds to finish then, and takes half a second now. The editor does the same while a GIF is being saved or copied.

All but one of the PC's cores encode, at least two. While pictures still come, about half of them rest, or they would slow down the storing.

A recording ends from the outside in: first nothing comes from the screen any more, then the reader, the pipeline, the encoding threads and the file. While a recording is paused, nobody follows the screen.

## Encoding

**Shared table.** All frames share one table of 255 colors that only grows: a color's place never changes, so frames written earlier stay right. The file reserves the full room for it and it is written again when it grows. As long as a recording has 255 colors in total, every pixel is exact and no frame pays for a table.

**A frame's own table.** When its colors don't fit, a frame gets its own table if that is worth the bytes. Both choices have a price: the bytes of the table plus 0.02 bytes for each unit of color error. Tables of 255, 127, 63, 31, 15, 7 and 3 colors compete.

**Only where something changed.** Whoever hands over a frame says which area can differ from the one before, and only that is copied and compared. The file is the same as when all of it is looked at.

**Against what is shown.** A pixel is compared with what a viewer sees now, not with the frame before, so small errors never add up. If what is there is at least as close as the best color in the table, it stays.

**Dithering** only where neighbors differ by less than a visible step (skies, gradients) and the table isn't exact. Three quarters of the error is passed on.

**Packing.** GIF's compression reuses earlier strings of pixels. All strings that fit are followed at once and the longest wins, then the closest. A pixel may be written as unchanged or as its own color where both look the same. In frames that aren't exact it may also be a color slightly off, by more in busy places than in calm ones, and never by more than a fixed limit. Changes smaller than 8192 pixels are always written as they are.

**Threads.** Comparing pictures and growing the shared table happen in order. The rest of a frame runs on any thread: a frame can paint a row as soon as the frame before it is done with that row, and packing needs nothing from other frames. The file is the same however the threads run.

The newest frame is held back, because a GIF states a frame's delay before its picture and the next picture may be the same. All others are in the file within a second, also while the screen stands still. A delay longer than 655 seconds takes extra frames of one unchanged pixel.

## Measured

Made on six clips of 800 by 600 pixels, 33 frames a second. Sizes in bytes. Still to be compared with GifCam.

| Clip | ffmpeg, no dithering | gifski, quality 100 | gifski, quality 80 | Ours |
|---|---|---|---|---|
| Menus | 139,386 | 770,248 | 327,212 | 144,962 |
| Scrolling a page | 7,642,208 | 9,940,918 | 7,123,015 | 5,782,394 |
| Typing | 19,517 | 70,773 | 65,443 | 18,435 |
| Moving photo | 14,697,593 | 15,862,916 | 6,931,815 | 12,816,358 |
| Dragging a window | 3,926,097 | 7,150,873 | 2,474,383 | 3,816,158 |
| Fading | 553,714 | 1,499,178 | 444,622 | 529,074 |

Likeness to the original (SSIM, 1 is identical): ours 0.977, 0.994, 1.000, 0.977, 0.982, 0.991. gifski at quality 80 has 0.972 for menus, 0.909 for the photo and 0.980 for fading.

Against ScreenToGif, on the same clips. Its own encoder was built from the public source and run by itself on Linux, with the program's way of leaving out what didn't change. In brackets the likeness to the original as PSNR in dB, over every eleventh frame, where more is closer.

| Clip | Ours | Default | "High quality" | "Graphics" |
|---|---|---|---|---|
| Menus | 144,962 (38.7) | 217,421 (37.2) | 218,136 (39.1) | 148,894 (35.5) |
| Scrolling a page | 5,782,394 (40.1) | 8,624,083 (41.4) | 8,358,510 (42.7) | 6,112,598 (37.2) |
| Typing | 18,435 (76.0) | 127,618 (58.6) | 127,668 (60.4) | 37,912 (87.1) |
| Moving photo | 12,816,358 (37.5) | 25,740,742 (39.3) | 25,154,519 (40.2) | 17,861,858 (35.0) |
| Dragging a window | 3,816,158 (40.2) | 5,061,658 (40.1) | 4,933,585 (41.4) | 3,975,179 (38.5) |
| Fading | 529,074 (47.3) | 1,010,636 (45.6) | 977,083 (45.6) | 732,712 (48.3) |

Ours is the smallest on all six, 25 to 86% smaller than its default. For the photo and scrolling its default is 1 to 2 dB closer to the original, in a file 1.5 to 2 times as large. Its two other encoders, KGy SOFT and System, were not run.

Encoding took 26 ms a frame for the photo, 7 ms for scrolling and under 2 ms for menus and typing, on four threads of a cloud machine.

Keeping a frame for editing took 0.6 ms for menus, 2.6 ms for scrolling and 7.5 ms for the photo, and 8, 144 and 717 KB, where the raw picture has 1,875 KB.

Recording in real time, with the clips side by side to fill the larger picture:

| Clip | 800 by 600, 33 a second | | 1920 by 1080, 50 a second | |
|---|---|---|---|---|
| | Work per frame, all threads | Finished after Stop | Work per frame, all threads | Finished after Stop |
| Menus | 3 ms | 1 ms | 13 ms | 13 ms |
| Typing | 2 ms | 2 ms | 14 ms | 17 ms |
| Scrolling a page | 27 ms | 51 ms | 92 ms | 1 s |
| Moving photo | 108 ms | 110 ms | 239 ms | 10 s |

No frame was left out, except for the photo that fills the whole screen: 85 of 250. Storing such a frame takes longer than the 20 ms there are for it.

Measured again on the test PC (8 cores) with the probe `RecordingSpeed`: 250 pictures of 1920 by 1080 made in memory, 50 a second, stored in a file, with four threads for the GIF. Where two runs differ, both are given.

| Clip | Packs to | Storing one, median | Slowest 1 in 100 | Pictures replaced | GIF ready after Stop |
|---|---|---|---|---|---|
| Page of text, one line changes | 1% | 1.8 to 1.9 ms | 2.6 to 3.4 ms | 0 | 5 to 12 ms |
| Moving photo, smooth | 29% | 19.3 ms | 27.8 to 28.7 ms | 0 to 20 | 8.5 to 8.8 s |
| Moving photo, grainy | 38% | 21.9 to 22.2 ms | 35.2 to 35.8 ms | 28 to 39 | 13.8 to 14.4 s |

- The grainy photo packs as well as the one measured in the cloud. It is just over the 20 ms, so about one picture in eight is replaced by a newer one. In both runs the probe itself was sometimes late with a picture, so some of those are its own doing.
- Handing over a picture took 0.02 ms at most, so the capture never waits.
- At the starting rate of 20 a second there are 50 ms for each picture, more than twice the median.

How many threads for the GIF, on the same PC, with writing and encoding below normal priority:

| Threads | Smooth photo: replaced, ready after Stop | Grainy photo: replaced, ready after Stop | Memory at its highest |
|---|---|---|---|
| 4 | 0, 8.7 s | 19, 14.6 s | 198 MB |
| 6 | 0, 4.4 s | 31, 8.5 s | 235 MB |
| 7 | 9, 3.8 s | 44, 6.8 s | 252 MB |
| 4 until Stop, then 7 | 0, 5.3 s | 20, 9.1 s | 241 MB |

One run each. The last row is what we do. The memory is without the made-up pictures.

Storing one picture on up to half of the PC's cores was tried and taken back. With cores to spare it helped: on GitHub's machines with four of them a photo took 12 to 14 ms instead of 20 to 22, there are 20 ms for each, and of 250 pictures none was replaced instead of up to 53. But a picture is only stored when the last of its threads is done, and while other programs keep every core busy, new threads wait long for their first turn. On the test PC, fully busy, only about 125 frames of a scrolling window were kept in six seconds, and 300 by the one thread.

Open: threads that stay, and a picture that never waits for one that hasn't begun.

A snip comes as quickly while a recording runs. On a machine of GitHub's, with real keys, the screen was dimmed 49 ms after Win+Shift+S with a recording running and 78 ms after it without one. That is the middle one of twelve each, and `GifJourney` checks that a recording never costs more than one picture of the screen.

Resizing uses a sinc filter in a Hamming window. Against sharper filters it saves 5 to 20% of the file, and text looks the same.

### What it costs while it records

Measured with the probe `RecordingCost` on the test PC while nothing else kept it busy: 6 seconds at 50 frames a second. The screen is made up, but its pictures lie on the graphics chip and come as the capture hands them over. "Before" is when the whole recorded area was read and compared for each frame.

| Clip | Processor for each frame, before | Now | Frames left out, before | Now |
|---|---|---|---|---|
| Only the pointer moves, 1920 by 1080 | 1.5 ms | 0.3 ms | 0 | 0 |
| Someone types, 1920 by 1080 | 6.3 ms | 0.8 ms | 0 | 0 |
| A page scrolls in half of the screen, 1920 by 1080 | 53.5 ms | 41.3 ms | 0 | 0 |
| A photo moves over the whole screen, 1920 by 1080 | 94.2 ms | 103.7 ms | 63 of 303 | 30 of 304 |
| Only the pointer moves, 3840 by 2160 | 12.7 ms | 1.8 ms | 4 of 302 | 5 of 305 |
| Someone types, 3840 by 2160 | 40.4 ms | 2.4 ms | 106 of 303 | 1 of 304 |
| A page scrolls in half of the screen, 3840 by 2160 | 88.0 ms | 109.4 ms | 166 of 301 | 36 of 304 |
| A photo moves over the whole screen, 3840 by 2160 | 103.5 ms | 108.3 ms | 241 of 301 | 241 of 305 |

One run each. Where a large part of the screen is new in every frame, there is nothing to save. Some of these take more time than before because fewer frames are left out, and what isn't encoded by Stop isn't counted.

So a video over a whole 4K screen can't be recorded well: four of five frames are missing. As a GIF it would hardly be of use either, since even so a second of it takes about 35 MB.

Since then the capture, the reader and the storing go before other programs. On the same PC, with another program keeping every core busy:

| Clip, 1920 by 1080 | Frames kept of about 300, before | Now |
|---|---|---|
| Someone types | 227 | 296 |
| A page scrolls in half of the screen | 187 | 302 |
| A photo moves over the whole screen | 114 | 210 |

The middle one of three runs or more.

### The real screen

One run of the probe `RecordScreen` on the test PC: 12 seconds of the whole screen, 1920 by 1080 at 75 Hz, 50 frames a second, while other programs kept all cores 87% busy.

- 600 pictures were read and stored, and none was replaced by a newer one. 13 of them were exactly like the one before, which then shows for longer, so the GIF has 587 frames.
- Reading a picture took 10.6 ms in the middle and 22 ms at most, storing it 8.1 ms and 22.6 ms. The first one was there after 37 ms.
- The clip's own clock says 11,960 ms where the GIF has 11,980. A frame's time is 30 ms behind that clock in the middle and 50 ms at most.
- The GIF of 71.9 MB was ready 78 ms after Stop. Read back, every frame has the right size and shows the right time.
- The pointer was in every frame, exactly where Windows had it. It didn't move in this run.
- The bar and the line were on the screen all the time and are in no frame.

For 30 seconds at 33 frames a second, with every core 100% busy with another program, 997 of 1000 frames were kept in one run. In another there were 851, with a gap of 220 ms, and no picture was replaced: the capture and the reader had waited for the processor. That was before they went first.

### A pinned GIF

Measured with the probe `PlayGif`, both at 1920 by 1080 and 20 frames a second.

| | 3,000 frames, someone types | 300 frames in which everything moves |
|---|---|---|
| Size of the file | 0.1 MB | 259 MB |
| Opening it | 81 ms | 223 ms |
| Reading a frame | 0.03 ms | 10 ms |
| Memory while it plays | 29 MB | 25 MB |
| One core of the processor | 0.5% | 21% |

## Targets

| What | Target | So far |
|---|---|---|
| Stop to preview, our part | 8 ms or less | Not measured |
| Stop to a finished GIF, when at most two frames wait | 100 ms or less | 78 ms for a whole screen on the test PC |
| Encoding | 25 ms or less for an entirely new 1280 by 720 frame | Not measured at this size |
| Capture | 0.5 ms or less for each step, and never waits for encoding | It never waits. The time of a step isn't measured |
| Evenness | Frames within 5 ms (root mean square) of when they should show | Not measured |
| Length | A one-minute clip is within 20 ms of one minute | Within 20 ms after 12 seconds. A minute isn't measured |
| Colors | Exact as long as a recording has 255 colors or fewer | Yes, tested |
| Size | Smaller than GifCam and ScreenToGif at the same look, on the same clips | Smaller than ScreenToGif. GifCam isn't compared |
| Not recording | No threads, timers or memory of the recorder | By design: there is no session then |

## Tests

- `GifReader` in `tests/` reads GIFs strictly by the specification and shares no code with the encoder. Other readers check the same files outside the repository.
- Random recordings must come back pixel by pixel; a file that is cut off must open; a full disk must come out as an error; the same clip must give the same file on every run.
- `PixelPackerTests` goes from one color to each one around it, and checks that it takes as few bytes as it can.
- `FrameClock` runs against made-up screens of 60, 75, 144, 240 and 1000 Hz.
- Clip editing: every operation and its undo, on small made-up clips.
- `RecordingPipeline` with a slow disk, a full disk, no memory left, and thrown away halfway. In each case the frames that were kept must be in the file or in the clip.
- `MarksTests`, `MarkHandTests` and `EditorMarksTests` make, drag and change marks without a window. `MarkPainterTests` paints them with Windows and looks at the pixels.
- `FrameRenderer`: frames in any order must look the same as each on its own.
- `ChangedAreasRecordingTests` records random screens, with windows that move, pages that scroll, a pointer and areas across every edge, while nobody keeps up. Each stored picture must be one that was shown, to the last pixel, and the GIF the same as from whole pictures.
- `TurnedScreenTests` plays Windows with a screen turned in each of the four directions, from the picture it hands out to the finished clip. Every frame must be what people would have seen.
- `FruitlessScreenTests` plays a screen of which a duplication never gives a picture, for a while or for good, also while Windows asks for an administrator.
- The editor's window: real, but unseen, and used the way Narrator does it, with what it would read out. Each test has a process of its own.
- The editor with the real app at the other end, as two processes with real files: saving, closing, a file in use, an app that is gone, and Windows shutting down.
- `Recordings` with real files, windows and threads, where only the screen is made up: every way a recording can end, several at once, a main thread that hangs, Windows ending with and without enough time, and what the next start finds.
- `WholeAppTests` goes through the real program, with its app, view, recorder and editor. Only the screen is made up: from the shortcut over the area and the card to the editor and the file in the folder, with a snip in the middle, Cancel and Undo, no folder, a window as the area, and Exit while it records.
- `GifJourney` in `probes/` makes GIFs as a person does, with real keys, a real mouse and the real program: with the pointer going round, with a pause, canceled and taken back, with a snip in the middle, with the bar and the area moved while it records, without the pointer (also when it is as large as it can be or has trails), drawn on, and edited with the mouse, with the keyboard alone and after it came back from the recent snips. It also compares how quickly a snip comes with a recording running and without. It runs only on a machine of GitHub's or in Windows Sandbox. A second run keeps pictures of each step, light and dark, at 100 and 150%, and a short one each in high contrast and with larger text, with `SnippingInPictures`, whose windows don't stay out of pictures.
- `VideoFileTests` writes videos with Windows' encoder and reads them again with Windows' decoder: the size, how long each frame shows, and how far the colors are from what was recorded. `VideoPictureTests` checks what goes into the encoder, and `VideoDeskTests` how one is written after the other.
- `GifClipTests` opens GIFs from their files and saves them again, whole and broken off. Every pixel must come back.
- `GifFrames` against `GifReader`, on our own GIFs and on hand-made ones with everything the format allows, and on about 1,000 damaged files.
- `RecordingFiles` runs on Windows only. One test ends a recording process the hard way: the temporary file must be gone, and the GIF must have all that was written.
