# Text of the GIF recorder

The words the app shows are in `src/text/English.inc`, also those of the bar, the tray menu and the preview of a GIF. This list only keeps what the frame editor and the settings page will need. A line moves over there when its window is built, with what Narrator says as a row of its own.

American spelling. "Whole" is a fixed line. "Parts" is a line with values put in: translate the full line and let the order change. Never join two rows. Names ending in One and Other are singular and plural. Tooltips repeat Text, and Narrator reads it unless its column says otherwise. Already there, so not listed: Play, Pause, Undo, Copy, Save, Cancel, Delete. To be shared with the app: Redo, Reset this page. Numbers alone (0:06, 13.6 KB, 400 × 400) are formatted by the system and need no row.

On the card of a GIF, the second line says why a recording ended by itself. It shows in every look, also Like Windows, and the first line stays the normal one, such as Saved to Client work.

| Name | Where it shows | Text | Narrator says | Whole or parts, and notes |
|---|---|---|---|---|
| previousFrame | Editor button | Previous frame | | Whole |
| nextFrame | Editor button | Next frame | | Whole |
| framePosition | Editor, beside the play buttons | Frame {0} of {1} | | Parts: frame number, number of frames |
| frameStrip | Editor, the strip | (not shown) | Frames | Whole |
| frameItem | Editor, below each frame in the strip | {2} s | Frame {0} of {1}, {2} seconds | Parts: frame number, number of frames, time as 0.90. Always plural |
| trimStart | Editor, left end of the strip | Drag to trim | Start of GIF | Whole |
| trimEnd | Editor, right end of the strip | Drag to trim | End of GIF | Whole |
| shownFor | Editor, before the time box | Shown for (seconds) | | Whole. Nothing after the box. Empty when chosen frames differ; under 0.02 becomes 0.02 |
| longer | Editor, time box | Longer | | Whole |
| shorter | Editor, time box | Shorter | | Whole |
| deleteFrameOne | Editor, tooltip of Delete | Delete frame | | Whole |
| deleteFrameOther | Editor, tooltip of Delete | Delete {0} frames | | Parts: number of frames. Off when all are chosen |
| deleteEveryOther | Editor menu | Delete every other frame | | Whole |
| crop | Editor button | Crop | | Whole |
| cropArea | Editor, while cropping | (not shown) | Crop area, {0} by {1} pixels | Parts: width, height |
| resize | Editor button | Resize | | Whole |
| resizeOption | Editor, Resize menu | {0}% ({1} × {2}) | {0} percent, {1} by {2} pixels | Parts: percent, width, height |
| freeze | Editor button | Freeze | Freeze part of the picture | Whole. The tooltip is what Narrator says |
| freezeHelp | Editor, below the picture while freezing | Paint over what should stay still. | | Whole. Fits one frame and several |
| brushSize | Editor, while freezing | Brush size | | Whole |
| done | Editor, ends Crop and Freeze | Done | | Whole. Cancel beside it |
| showPointer | Editor button; GIF page | Show pointer | | Whole |
| showChanges | Editor button | Show changes | | Whole |
| showChangesNote | Editor, below the picture while on | Green marks what stays the same. It isn't in the GIF. | | Whole |
| backAndForth | Editor menu | Play back and forth | | Whole |
| finishedGif | Editor, before the pixels, length and size | Finished GIF | Finished GIF, {0} by {1} pixels, {2}, {3} | Parts: width, height, length as 0:06, size as 16.5 KB |
| closeQuestion | Editor, closing with unsaved changes | Do you want to save changes to this GIF? | | Whole. Buttons: Save, Don't save, Cancel |
| dontSave | Editor, same question | Don't save | | Whole |
| fileInUse | Editor, after Save | Couldn't save. Another app is using this file. Close it there and save again. | | Whole |
| pageGif | Settings, list and page title | GIF | | Whole |
| framesPerSecond | GIF page | Frames per second | | Whole. Choices are the numbers 10, 20, 33, 50 |
| framesPerSecondHelp | GIF page | Higher looks smoother and makes larger files. | | Whole |
| showPointerHelp | GIF page, below Show pointer | You can change this later for each GIF. | | Whole |
