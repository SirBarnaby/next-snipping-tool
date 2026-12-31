// Every word the app shows, in US English. Read it aloud from top to bottom before a stage ends.
//
// {0} and {1} are values put in when it is shown. They may stand anywhere, so a translation can
// change their order. Never join two rows into a sentence. One and Other are for 1 and for more.
// Buttons and labels have no full stop, sentences do.

// Toolbar, as tooltips and for Narrator
SNIP_TEXT(RectangleSnip, L"Rectangular snip")
SNIP_TEXT(FreeformSnip, L"Freeform snip")
SNIP_TEXT(WindowSnip, L"Window snip")
SNIP_TEXT(FullScreenSnip, L"Full screen snip")
SNIP_TEXT(PanelButton, L"Panel")
SNIP_TEXT(DelayButton, L"Delay")
SNIP_TEXT(WhereSnipsGo, L"Where snips go: {0}")
SNIP_TEXT(SnipLater, L"Snip in {0} seconds")
SNIP_TEXT(ChooseAreaLater, L"Choose an area in {0} seconds")
SNIP_TEXT(SnipToolbar, L"Snipping toolbar")
SNIP_TEXT(PreviewWindow, L"Snip preview")
SNIP_TEXT(TooltipWithShortcut, L"{0} ({1})")
// Below the toolbar, after a key that can't do anything
SNIP_TEXT(NoFolderOpen, L"No folder is open in File Explorer.")
SNIP_TEXT(NoFolderWithNumber, L"No folder has the number {0}.")
SNIP_TEXT(NoLastArea, L"There's no last area yet.")

// Panel
SNIP_TEXT(PanelPosition, L"Position")
SNIP_TEXT(PanelSize, L"Size")
SNIP_TEXT(PanelColor, L"Color")
SNIP_TEXT(PanelFolder, L"Folder")
SNIP_TEXT(AreaSize, L"{0} x {1}")
// The two lines of the small panel, before the numbers
SNIP_TEXT(Across, L"X")
SNIP_TEXT(Down, L"Y")

// Where snips go
SNIP_TEXT(ClipboardOnly, L"Clipboard only")
SNIP_TEXT(ExplorerFolder, L"Folder open in File Explorer")
SNIP_TEXT(ChooseFolderMenu, L"Choose a folder...")

// Preview, first line
SNIP_TEXT(Copied, L"Copied")
SNIP_TEXT(SavedOne, L"Saved to {0}")
SNIP_TEXT(SavedOther, L"{0} saved to {1}")
SNIP_TEXT(SavingStopped, L"Saving stopped")
SNIP_TEXT(CopiedSavingOff, L"Copied. Saving is off.")
SNIP_TEXT(CouldNotSave, L"Couldn't save to {0}.")
SNIP_TEXT(CopyText, L"Copy text")
SNIP_TEXT(TextCopied, L"Text copied")
SNIP_TEXT(NoTextFound, L"No text found")
SNIP_TEXT(CouldNotCopy, L"Couldn't copy. Another app is using the clipboard.")
SNIP_TEXT(ChangesNotSaved, L"Couldn't save the changes.")
SNIP_TEXT(GifAsBefore, L"The GIF is as it was before.")
SNIP_TEXT(SnipAsBefore, L"The snip is as it was before.")
// Snips and GIFs together, on the card and in the tray menu
SNIP_TEXT(WaitingOne, L"1 not saved yet")
SNIP_TEXT(WaitingOther, L"{0} not saved yet")

// Preview, second line when saving failed
SNIP_TEXT(FolderGone, L"The folder was moved or deleted.")
SNIP_TEXT(DiskFull, L"The disk is full.")
SNIP_TEXT(NoPermission, L"You don't have permission to save there.")
SNIP_TEXT(DriveGone, L"Drive {0} isn't connected.")
SNIP_TEXT(NetworkGone, L"The network folder isn't available.")
SNIP_TEXT(FileInUse, L"Another app is using this file.")
// Preview, second line when a part of the snip is black
SNIP_TEXT(ForbiddenWindow, L"This window doesn't allow snips.")

// Preview, buttons
SNIP_TEXT(SaveTo, L"Save to {0}")
// The small button with a folder on it, beside the one above
SNIP_TEXT(SaveElsewhere, L"Save to another folder")
SNIP_TEXT(MoveElsewhere, L"Move to another folder")
SNIP_TEXT(StopSaving, L"Stop saving")
SNIP_TEXT(SaveThisToo, L"Save this too")
SNIP_TEXT(SaveTheseToo, L"Save these {0} too")
SNIP_TEXT(ChooseFolder, L"Choose a folder")
SNIP_TEXT(OpenFolder, L"Open folder")
SNIP_TEXT(Pin, L"Pin")
SNIP_TEXT(Draw, L"Draw")
SNIP_TEXT(Move, L"Move")
SNIP_TEXT(Undo, L"Undo")
SNIP_TEXT(EditGif, L"Edit")

// Recording a GIF. The bar beside the recorded area, and the tray menu
SNIP_TEXT(RecordGif, L"Record a GIF")
SNIP_TEXT(Pause, L"Pause")
SNIP_TEXT(Resume, L"Resume")
SNIP_TEXT(Stop, L"Stop")
SNIP_TEXT(Paused, L"Paused")
SNIP_TEXT(GifSizeSoFar, L"GIF size so far")
SNIP_TEXT(CannotRecordWindow, L"A window here doesn't allow recording. It will be black in the GIF.")
SNIP_TEXT(RecordingGif, L"Recording a GIF")
SNIP_TEXT(RecordingPaused, L"Recording paused")

// The same for Narrator, where the words on the button say too little
SNIP_TEXT(RecordingControls, L"Recording controls")
SNIP_TEXT(RecordingTime, L"Recording time")
SNIP_TEXT(PauseRecording, L"Pause recording")
SNIP_TEXT(ResumeRecording, L"Resume recording")
SNIP_TEXT(StopRecording, L"Stop recording")
SNIP_TEXT(CancelRecording, L"Cancel recording")
SNIP_TEXT(RecordingStarted, L"Recording started")
SNIP_TEXT(RecordingResumed, L"Recording resumed")

// Preview of a GIF, first line
SNIP_TEXT(CouldNotRecord, L"Couldn't start recording.")
SNIP_TEXT(RecordingCanceled, L"Recording canceled")
SNIP_TEXT(NothingRecorded, L"Nothing was recorded")
SNIP_TEXT(CouldNotFinishGif, L"Couldn't finish the GIF.")
SNIP_TEXT(FinishingGif, L"Finishing the GIF")
SNIP_TEXT(GifReady, L"GIF ready")
SNIP_TEXT(RecordingFound, L"Recording found")

// Preview of a GIF, second line when the recording ended by itself
SNIP_TEXT(StoppedAsleep, L"Stopped when the PC went to sleep.")
SNIP_TEXT(StoppedLocked, L"Stopped when the PC was locked.")
SNIP_TEXT(StoppedScreenChanged, L"Stopped because the screen changed.")
SNIP_TEXT(StoppedDiskFull, L"Stopped because the disk is full.")
SNIP_TEXT(StoppedRestarted, L"Stopped because the app restarted.")
SNIP_TEXT(StoppedClosed, L"Stopped when the app closed unexpectedly.")
SNIP_TEXT(StoppedEarly, L"Stopped early.")

// Preview of a GIF, button and picture. The picture's are for Narrator
SNIP_TEXT(Play, L"Play")
SNIP_TEXT(GifPictureOne, L"GIF, 1 second")
SNIP_TEXT(GifPictureOther, L"GIF, {0} seconds")

// Name of the file: the date as 2026-12-22 and the time as 211529
SNIP_TEXT(GifFileName, L"Recording {0} {1}.gif")

// Frame editor: the window's name, until the GIF has a file
SNIP_TEXT(EditorTitle, L"Edit GIF")

// Frame editor: buttons and menu, also as tooltips. Pause is the same word as for a recording
SNIP_TEXT(DeleteFrameOne, L"Delete frame")
SNIP_TEXT(DeleteFrameOther, L"Delete {0} frames")
SNIP_TEXT(Resize, L"Resize")
SNIP_TEXT(ResizeOption, L"{0}% ({1} x {2})")
SNIP_TEXT(Freeze, L"Freeze")
SNIP_TEXT(ShowPointer, L"Show pointer")
SNIP_TEXT(ShowChanges, L"Show changes")
SNIP_TEXT(DeleteEveryOther, L"Delete every other frame")
SNIP_TEXT(Speed, L"Speed")
SNIP_TEXT(SpeedOption, L"{0}% ({1} s)")
SNIP_TEXT(SpeedOptionFewer, L"{0}% ({1} s, {2})")
SNIP_TEXT(FramesFewerOne, L"1 frame fewer")
SNIP_TEXT(FramesFewerOther, L"{0} frames fewer")
SNIP_TEXT(BackAndForth, L"Play back and forth")
SNIP_TEXT(PreviousFrame, L"Previous frame")
SNIP_TEXT(NextFrame, L"Next frame")

// Frame editor: around the picture
SNIP_TEXT(FramePosition, L"Frame {0} of {1}")
SNIP_TEXT(FrameSeconds, L"{0} s")
SNIP_TEXT(ShownFor, L"Shown for (seconds)")
SNIP_TEXT(Longer, L"Longer")
SNIP_TEXT(Shorter, L"Shorter")
SNIP_TEXT(DragToTrim, L"Drag to trim")
SNIP_TEXT(FreezeHelp, L"Paint over what should stay still.")
SNIP_TEXT(FreezeSome, L"Paint over what should stay still in the {0} chosen frames.")
SNIP_TEXT(BlurHelp, L"Drag over what should be hidden.")
SNIP_TEXT(BlurOne, L"Drag over what should be hidden in this frame.")
SNIP_TEXT(BlurSome, L"Drag over what should be hidden in the {0} chosen frames.")
SNIP_TEXT(BrushSize, L"Brush size")
SNIP_TEXT(ShowChangesNote, L"Green marks what stays the same. The green isn't in the GIF.")
SNIP_TEXT(ShowChangesFirst, L"Everything in the first frame is new, so nothing is green.")
SNIP_TEXT(FinishedGif, L"Finished GIF")

// Frame editor: for Narrator, where the words on the screen say too little
SNIP_TEXT(FreezePart, L"Freeze part of the picture")
SNIP_TEXT(BlurPart, L"Blur part of the picture")
SNIP_TEXT(ResizeOptionName, L"{0} percent, {1} by {2} pixels")
SNIP_TEXT(SpeedOptionName, L"{0} percent, {1} seconds")
SNIP_TEXT(SpeedOptionFewerName, L"{0} percent, {1} seconds, {2}")
SNIP_TEXT(FrameStrip, L"Frames")
SNIP_TEXT(FrameName, L"Frame {0} of {1}, {2} seconds")
SNIP_TEXT(TrimStart, L"Start of GIF")
SNIP_TEXT(TrimEnd, L"End of GIF")
SNIP_TEXT(TrimHelp, L"Use the arrow keys to trim.")
SNIP_TEXT(CropAreaPlace, L"Crop area, {0} by {1} pixels, {2} from the left, {3} from the top")
SNIP_TEXT(FinishedGifName, L"Finished GIF, {0} by {1} pixels, {2} seconds, {3}")

// Frame editor: keys, for the tooltips
SNIP_TEXT(SpaceKey, L"Spacebar")
SNIP_TEXT(LeftKey, L"Left arrow")
SNIP_TEXT(RightKey, L"Right arrow")

// Frame editor: closing and saving
SNIP_TEXT(SaveChangesQuestion, L"Do you want to save changes to this GIF?")
// Windows shows this one while it waits to shut down
SNIP_TEXT(GifNotSavedYet, L"Your GIF isn't saved yet.")
SNIP_TEXT(CouldNotCopyGif, L"Couldn't copy the GIF.")
SNIP_TEXT(CouldNotFreeze, L"Couldn't freeze this part.")
SNIP_TEXT(CouldNotBlur, L"Couldn't blur this part.")
// While a GIF is read again whose recording is gone
SNIP_TEXT(OpeningGif, L"Opening the GIF")
SNIP_TEXT(CouldNotOpenGif, L"Couldn't open the GIF.")

// Everywhere
SNIP_TEXT(Copy, L"Copy")
SNIP_TEXT(Delete, L"Delete")
SNIP_TEXT(Save, L"Save")
SNIP_TEXT(SaveAs, L"Save as")
SNIP_TEXT(Cancel, L"Cancel")
SNIP_TEXT(Close, L"Close")
SNIP_TEXT(Settings, L"Settings")

// Pins, right-click menu
SNIP_TEXT(ActualSize, L"Actual size")
SNIP_TEXT(CloseAllPins, L"Close all pins")
// Here and in the settings
SNIP_TEXT(PinBorder, L"Border")
SNIP_TEXT(NoBorder, L"None")
SNIP_TEXT(ThinBorder, L"Thin")
SNIP_TEXT(ThickBorder, L"Thick")
SNIP_TEXT(PinShadow, L"Shadow")

// Drawing on a snip. "Snip" is what Narrator calls the picture
SNIP_TEXT(SnipName, L"Snip")
SNIP_TEXT(Redo, L"Redo")
SNIP_TEXT(Crop, L"Crop")
SNIP_TEXT(ArrowTool, L"Arrow")
SNIP_TEXT(BoxTool, L"Box")
SNIP_TEXT(TextTool, L"Text")
SNIP_TEXT(BlurTool, L"Blur")
SNIP_TEXT(RemoveBlur, L"Remove blur")
SNIP_TEXT(CropArea, L"Crop area, {0} by {1} pixels")
SNIP_TEXT(Done, L"Done")
SNIP_TEXT(CtrlKey, L"Ctrl+{0}")
SNIP_TEXT(WinKey, L"Win+{0}")
SNIP_TEXT(AltKey, L"Alt+{0}")
SNIP_TEXT(ShiftKey, L"Shift+{0}")
SNIP_TEXT(PrintScreenKey, L"PrtScn")
SNIP_TEXT(InsertKey, L"Insert")
SNIP_TEXT(DeleteKey, L"Delete")
SNIP_TEXT(HomeKey, L"Home")
SNIP_TEXT(EndKey, L"End")
SNIP_TEXT(PageUpKey, L"PgUp")
SNIP_TEXT(PageDownKey, L"PgDn")
SNIP_TEXT(EnterKey, L"Enter")
SNIP_TEXT(EscKey, L"Esc")
SNIP_TEXT(TabKey, L"Tab")
// The kinds of files in Windows' own window for saving
SNIP_TEXT(PngPicture, L"PNG picture")
SNIP_TEXT(GifPicture, L"GIF")
SNIP_TEXT(SaveSnipQuestion, L"Do you want to save changes to this snip?")
SNIP_TEXT(DontSave, L"Don't save")
// Windows shows this one while it waits to shut down
SNIP_TEXT(DrawingNotSaved, L"Your drawing isn't saved yet.")
SNIP_TEXT(CouldNotCopySnip, L"Couldn't copy the snip.")
SNIP_TEXT(TryAgain, L"Try again.")

// Settings: pages
SNIP_TEXT(PageGeneral, L"General")
SNIP_TEXT(PageFolders, L"Folders")
SNIP_TEXT(PagePanel, L"Crosshair panel")
SNIP_TEXT(PagePreview, L"Preview")
SNIP_TEXT(PagePins, L"Pins")
SNIP_TEXT(PageGif, L"GIF")
SNIP_TEXT(PageShortcuts, L"Shortcuts")
SNIP_TEXT(PageAbout, L"About")
SNIP_TEXT(ResetPage, L"Reset this page")
SNIP_TEXT(On, L"On")
SNIP_TEXT(Off, L"Off")

// Settings: General
SNIP_TEXT(StartAtSignIn, L"Start when I sign in")
SNIP_TEXT(LookGroup, L"Look")
SNIP_TEXT(LookLikeWindows, L"Like Windows")
SNIP_TEXT(LookWithExtras, L"With extras")
SNIP_TEXT(LookCustom, L"Custom")
SNIP_TEXT(ToolbarGroup, L"Toolbar buttons")
SNIP_TEXT(GifButton, L"Record a GIF")
SNIP_TEXT(FolderButton, L"Folder")
SNIP_TEXT(SnipsGroup, L"Snips")
SNIP_TEXT(PointerInSnips, L"Show pointer in snips")
SNIP_TEXT(DrawingGroup, L"Drawing")
SNIP_TEXT(DrawTools, L"Show arrow, box, text and blur when drawing")
SNIP_TEXT(TrayGroup, L"Notification area")
SNIP_TEXT(ShowTrayIcon, L"Show icon in the notification area")

// Settings: Folders
SNIP_TEXT(FoldersHelp, L"Press a number while you snip to save to its folder.")
SNIP_TEXT(FoldersHelpEmpty, L"Add a folder, then press its number while you snip to save there.")
SNIP_TEXT(AddFolder, L"Add a folder")
SNIP_TEXT(RemoveFolder, L"Remove")
SNIP_TEXT(RemoveNamed, L"Remove {0}")
SNIP_TEXT(NumberNamed, L"Number for {0}")
SNIP_TEXT(FolderInUse, L"In use")
SNIP_TEXT(ExplorerMenu, L"Show \"Save snips here\" when I right-click a folder")
SNIP_TEXT(KeepSnips, L"Keep copied snips for a day")
SNIP_TEXT(KeepSnipsHelp, L"You can still save them, or paste them into File Explorer as files.")

// Settings: Crosshair panel
SNIP_TEXT(ShowPanel, L"Show panel")
SNIP_TEXT(ShowPanelHelp, L"Tab turns it on and off while you snip.")
SNIP_TEXT(PanelStyleGroup, L"Style")
SNIP_TEXT(PanelFull, L"Full")
SNIP_TEXT(PanelMinimal, L"Minimal")
SNIP_TEXT(InPanelGroup, L"Show in panel")
SNIP_TEXT(Magnifier, L"Magnifier")
SNIP_TEXT(PanelColorHelp, L"Press C while you snip to copy it.")
SNIP_TEXT(PanelPlaceGroup, L"Panel location")
SNIP_TEXT(BesidePointer, L"Next to the pointer")
SNIP_TEXT(InCorner, L"Top corner")
SNIP_TEXT(LinesGroup, L"Lines")
SNIP_TEXT(GuideLines, L"Guide lines")
SNIP_TEXT(UseAccent, L"Use accent color")
SNIP_TEXT(UseAccentHelp, L"When off, lines are white.")

// Settings: Preview, Pins, GIF, Shortcuts, About. The folder is the name in the pictures there
SNIP_TEXT(SampleFolder, L"Client work")
SNIP_TEXT(PlaySound, L"Play a sound")
SNIP_TEXT(ButtonsGroup, L"Buttons")
SNIP_TEXT(PinEverywhere, L"Show on every desktop")
SNIP_TEXT(PinBorderColor, L"Border color")
SNIP_TEXT(AccentBorder, L"Accent")
SNIP_TEXT(GrayBorder, L"Gray")
SNIP_TEXT(PinsHelp, L"Scroll to zoom. Ctrl+scroll to fade. Double-click to close.")
SNIP_TEXT(GifPointer, L"Show pointer")
SNIP_TEXT(GifPointerHelp, L"You can change this later for each GIF.")
SNIP_TEXT(GifRate, L"Frames per second")
SNIP_TEXT(GifRateHelp, L"Higher looks smoother and makes larger files.")
SNIP_TEXT(TakeASnip, L"Take a snip")
SNIP_TEXT(ShortcutsHelp, L"Choose the keys to change them.")
SNIP_TEXT(TakeASnipHelp, L"If you change this or turn it off, Win+Shift+S opens the snipping tool that comes with Windows.")
SNIP_TEXT(LastAreaHelp, L"Press R while you snip to take the last area again.")
SNIP_TEXT(PinLastSnip, L"Pin the last snip")
SNIP_TEXT(SaveLastSnip, L"Save the last snip")
SNIP_TEXT(PressNewKeys, L"Press the new keys")
SNIP_TEXT(KeysNamed, L"Keys for \"{0}\": {1}")
SNIP_TEXT(KeysTaken, L"Windows or another app uses these keys.")
SNIP_TEXT(KeysInUse, L"You use these keys for \"{0}\".")
SNIP_TEXT(KeysTooFew, L"Use Win, or two of Ctrl, Alt and Shift, with a letter, number or function key.")
SNIP_TEXT(Version, L"Version {0}")
SNIP_TEXT(CopyDetails, L"Copy details for support")
SNIP_TEXT(DetailsCopied, L"Details copied")

// The app's name. It stands here and nowhere else.
SNIP_TEXT(AppName, L"The Next Snipping Tool")
SNIP_TEXT(StartDescription, L"Take snips, draw on them and record GIFs")
SNIP_TEXT(NewerIsInstalled, L"A newer version is already installed.")
// After the app was removed
SNIP_TEXT(LeftUnsaved, L"Some snips or GIFs couldn't be saved. They are still in {0}.")

// File Explorer
SNIP_TEXT(SaveSnipsHere, L"Save snips here")

// Notification area
SNIP_TEXT(NewSnip, L"New snip")
SNIP_TEXT(RecentSnips, L"Recent snips")
SNIP_TEXT(RecentGif, L"GIF, {0}")  // a time, such as 9:15 PM
SNIP_TEXT(RecentYesterday, L"Yesterday, {0}")
SNIP_TEXT(RecentGifYesterday, L"GIF, yesterday, {0}")
SNIP_TEXT(SavingTo, L"Saving to {0}")
SNIP_TEXT(Exit, L"Exit")
