# State on 31 December 2026

"The Next Snipping Tool" is out, and this is version 1.3.0. `.\Build.ps1` builds it and runs 112 tests. One of them, for the clipboard, only runs while the PC is unlocked.

## There

A snip from Win+Shift+S to the file, with its preview, clipboard, folders, drawing and pins, and a GIF from Win+Shift+G to its editor. The settings window, start at sign-in and "Save snips here" in File Explorer. All of it was tested without anything on the screen. The journeys in `probes` do all of it with a real mouse and keyboard on a machine of GitHub's. Nobody has used it by hand yet.

New in 1.1.0:

- A folder that is picked in a menu gets a number and stays there after "Clipboard only".
- The toolbar is 48 pixels high in every look and has a button for the settings. While snips are only copied, its button for folders is just the icon.
- Beside the crosshair there can be two small lines, X and Y, in place of the panel.
- Save in the window for drawing asks for a place if the snip has none, and Save as always does.
- The card is only the picture, as wide as Windows' own notifications, until something points at it. Then a strip above has the text and the cross, and one below the buttons. They are there from the start if they are what the card is for, after a snip by touch, and while Narrator runs. In Like Windows it is laid out as before.
- A folder beside Save on the card saves one snip somewhere else. It and Move open the person's own list of folders first.
- The notification sound that is set in Windows, with each card. Windows' own tool brings a shutter, but nothing in its code plays it.
- A thin line in the accent color and the shadow of a window around pins. The line can be thick, gray or none.

New in 1.2.0:

- The dimming, the toolbar and the flash of a snip of the whole screen come and go as in Windows' own tool, and the card as its notification does. The strips on the card fade. A closed pin shrinks and fades with its shadow, as Windows closes a window. None of it holds anything up, and none of it happens if animations are off in Windows. On GitHub's machine the screen began to dim 44 ms after S, and Windows' own tool took 360 ms there.
- The card gives way where it is pressed, by the angles and the times of Windows' own notification, and after a click it leaves like that one. Windows' own always turns as if its upper left was pressed. A swipe that wasn't far enough glides back, and a card that is swiped stays under a real mouse, which it didn't before. Every button goes back a little while it is held down, also the cross and the one that plays. A small picture of the snip hangs on the pointer while it is dragged out, and a freeform one keeps its shape there and in the menu of recent snips.
- A snip that was just moved can go back to its old folder at once, also if the new one is slow to answer.

New in 1.3.0:

- The GIF editor is a tool with everything in sight: color modes, frame rate, speed and size, Freeze, Blur and Fill, and words, lines and shapes that can be changed later. `gif-recorder.md` says all of it.
- The recorded area can be moved while it records, also to another screen, and the bar beside it is lower and says more.
- Snips are drawn on with the same marks as GIFs. Each one can be chosen, moved, resized and copied until the window is closed.
- The card comes up two redraws later, once Windows has its new picture for certain. On another screen a strip of the last snip could be on it before.
- Around a freeform snip the card shows, where it was black.
- The buttons of the card stay while the mouse rests on it after a click. They could fade until it moved again.

After 1.3.0:

- After a tap with a finger or a pen the card goes when its time is over. It stayed until something else was touched, and so did a card that came up where the finger had been. Its buttons stay until then, for another tap.
- A snip can be saved as JPG and as GIF too, and stays that when it is moved, drawn on and saved again, or waits for its folder. Our own copy is a PNG in every case. What is see-through around a freeform snip is white in a JPG and stays see-through in a GIF.
- "Save as" over a file of the person's that failed, as on a full disk, no longer makes the next "Move to another folder" delete that file.
- Share, Print and Open with were tried on Windows 10 (19045) with a window and with a pin: each comes to the front and above the pin, "Print Pictures" goes below it again once something else is used, and a page was printed into a file.
- The window for drawing on a snip has two modes. Easy is the app for snips that comes with Windows over again: the same see-through top, places, pens, menus, zoom and corners for cropping, two rows when it is narrow, and the size and place it was left with. Pro has every tool of the GIF editor in rows at the top, with the exact place and size of each mark, a border, turning and a menu for the right button. Changing between them keeps what is drawn and can be undone.
- Whoever had arrow, box, text and blur begins in Pro after the update, and anyone new in Easy. The choice is in the window and in Settings, General.
- A snip can be pinned from that window as it looks there.
- New takes the next snip from that window, at once or after 3 or 10 seconds, and Open file shows a picture from the PC. Either opens where the window before stood, and Esc brings that one back. A photo that was taken with the camera upright is upright. A GIF that moves opens in the GIF editor.
- Another picture, such as a logo, can be put over a GIF, and over a snip in Pro mode. It is a mark like the others: moved, resized, turned with the snip, and as see-through as somebody wants.
- In Easy the clipboard gets the snip by itself after each line, Undo, Redo and crop, as in Windows' own window, but only while this snip is still on it. In Pro it takes Copy or Save. Closing asks in both as long as nothing was saved or copied by hand.
- The right button opens the menu of the snip in both modes too. In Pro it is about a mark while one is chosen.
- A snip has one menu, on its card and on its pin, with the same commands in the same order and the keys beside them: Save, Save as, Move, Share, Print, Open with and the rest. A pin had no way to save. "..." on the card opens it too, and has a switch under Preview. A pin hears Ctrl+S, Ctrl+Shift+S, Ctrl+P and Ctrl+0 besides Ctrl+C.
- After a menu of the card the keys are back where they were. They went to a window of ours that nobody sees. Windows' own windows for files come above pins now.
- If a snip is saved over the file of another one, deleting that other one no longer deletes the file.
- Whoever installs the app gets hints, each once and only when it helps. After setup a card names the keys for a snip, in place of the settings window. The first snip's card says that there is more to it, and a line below the first pin what the mouse does with it. After three snips in a row the toolbar offers a folder for them, also to those who had the app before and never chose one. None of it takes a click or holds up a snip. "Show hints" under General turns them off, and Like Windows has none.
- F1 while an area is chosen shows the names of the buttons and what the other keys do, and hides them again.

## Waits for the real screen

The PC has to be unlocked with nobody using it, and not under load for anything that is timed.

1. Done: `ShortcutTest` passed on the test PC as a guest, and it passes on a machine of GitHub's with each push. Windows Sandbox would need a restart and isn't needed any more.
2. Done: `ViewSpeed`, `SharedCapture` and `CaptureTiming`, at 75 Hz and with every core busy. The screen is dimmed 18 ms after the app hears of the shortcut, 21 ms at most. The first snip after a start took 81 ms, until the view drew its toolbar and panel once at its start. Now it takes 12 to 20 ms. The snip is in memory 2 ms after the button is let go.
3. Done: `StuckWindow`, with and without `noghosts`. On GitHub's machine (Windows Server 2022, no graphics chip) cloaking takes a hanging window off the screen after 47 ms, and it stays away. Windows 10 does the same, after 12 to 35 ms. The restart after a hang relies on that.
4. Done: settings, drawing, preview, pins and the snip view were looked at with `Showroom`, which shows them only while nobody uses the PC and keeps pictures of these windows alone. With `unseen` it draws settings and drawing into pictures without showing them, also while the PC is used.
5. Done for Windows' own snipping bar: its buttons are 48 pixels, one pixel from the top, it dims by 60% and follows light and dark as chosen for apps. It takes about 640 ms to come. It has the same gray, #BABABA, whether black, white, red, blue or green is behind it. In dark it is #1A1A1A. Our toolbar in that look differs from it by 3 of 255 at most, in every pixel, at 100%, in light and in dark. Its notification is still to be compared.
6. Pins on every desktop, and how it feels to move, zoom and fade them.
7. The sound, and the shadow of a pin while it is dragged. Tests never play anything. A snip with a finger and a finger on the card, for which there is no screen here. The card was tried with a finger and a pen that Windows itself makes (`InjectTouchInput`, `InjectSyntheticPointerInput`).
8. Drawing with a pen. The mouse draws with every tool in `SnipJourney` and `LooksJourney`.

## Still to build

- Everything promised for the first version is written, and all of it has passed `SnipJourney` with a real mouse and keyboard.
- Signing the program and its setup file, which needs a certificate. The publisher has the app's name for now.

## Open

A certificate and a public download.

The icon beside the clock. Windows' own tool has none, because the shell itself hears Win+Shift+S and starts it. On this Windows 10 the shell seems to name that tool directly (`twinui.pcshell.dll` has its name, and no file of the shell has `ms-screenclip:`), so another program can't be put in its place there. That is read from the files and wasn't tried. Flameshot registers for that address, and its help says that Win+Shift+S then asks which of the two to use, without naming a version of Windows. As it is, something of ours has to keep listening, but it needs no icon: it could come up only while a GIF is recorded or a snip waits, with "New snip", "Record a GIF" and "Settings" on the app's entry in the Start menu.
