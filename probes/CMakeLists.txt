# Stage 0 probes: small programs that prove or time one thing on a real PC.
# They are not part of the app.
function(snip_add_probe name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE snip_options powrprof user32 wtsapi32 ${ARGN})
  snip_bring_checker(${name})
endfunction()

# Safe on a desktop in use: shows nothing, presses nothing, keeps no picture.
snip_add_probe(CaptureTiming d3d11 dxgi gdi32 user32)

# Shows a small square in the lower right for a few seconds. Takes no focus or input.
snip_add_probe(ExcludeFromCapture d3d11 dcomp dwmapi dxgi gdi32 user32)

# Shows the same kind of square, to time redraws and ways of revealing a window.
snip_add_probe(FrameTiming d3d11 dcomp dwmapi dxgi user32)

# Uses the app's own capture, as a snip and a recording would. Dims the screen ten times.
snip_add_probe(SharedCapture snip_screen d3d11 dwmapi dxgi)

# Times the app's own view, from the shortcut to the finished snip. Dims the screen sixty times.
snip_add_probe(ViewSpeed snip_view d3d11 dwmapi dxgi)

# Opens a sample settings window for four seconds, made of Windows' own controls.
snip_add_probe(NativeSettings d3d11 dwmapi dxgi gdi32 user32 windowscodecs windowsapp)
snip_use_controls(NativeSettings)

# Draws the preview, the toolbar and the panel into files. Shows nothing.
snip_add_probe(Pictures snip_files snip_recorder snip_ui gdi32 ole32 windowscodecs)

# Opens the GIF editor with a made-up recording, unseen, to look at it and to time it.
snip_add_probe(EditGif snip_editor d3d11 dwmapi dxgi gdi32 ole32 uiautomationcore windowscodecs)
snip_use_controls(EditGif)

# Draws the app's icon into a file. Shows nothing.
snip_add_probe(AppIcon snip_files snip_ui ole32)

# Shows the app's own windows for some seconds, if nobody uses the PC.
snip_add_probe(Showroom snip_app dwmapi gdi32)
snip_use_controls(Showroom)

# Hangs a small square of its own on purpose and takes it away again.
snip_add_probe(StuckWindow d3d11 dcomp dwmapi dxgi gdi32)

# Presses keys. Runs only in Windows Sandbox, see sandbox/README.md.
snip_add_probe(ShortcutTest snip_keys dwmapi)

# Shows nothing. Keeps the processor busy for a minute with made-up pictures.
snip_add_probe(RecordingSpeed snip_recorder)

# What a recording costs while it runs, with a made-up screen on the graphics chip
snip_add_probe(RecordingCost snip_recorder d3d11 dxgi ole32)

# Records the screen for twelve seconds and saves nothing of what it saw. Shows a small moving
# window meanwhile.
snip_add_probe(RecordScreen snip_recorder d3d11 dcomp dwmapi dxgi gdi32 shell32)

# Shows nothing. Reads and plays a long GIF, which it makes in the folder for temporary files.
snip_add_probe(PlayGif snip_recorder)

# Makes GIFs as a person does, with real keys and a real mouse. Refuses to start where somebody works.
snip_add_probe(GifJourney snip_recorder snip_files snip_link d3d11 dcomp dwmapi dxgi gdi32 ole32 oleaut32 uiautomationcore windowscodecs)

# The app with its windows in every picture of the screen, only for GifJourney to keep pictures of
# them. Never give it to anyone.
add_executable(SnippingInPictures WIN32 ../src/app/Main.cpp InPictures.cpp ${PROJECT_BINARY_DIR}/App.rc)
target_link_libraries(SnippingInPictures PRIVATE snip_app snip_editor)
snip_use_controls(SnippingInPictures)
snip_bring_checker(SnippingInPictures)

# Takes snips as a person does, with real keys and a real mouse, and times them beside Windows' own
# tool. Refuses to start where somebody works.
snip_add_probe(SnipJourney snip_files snip_link snip_settings dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)

# Only while the motion is being built.
snip_add_probe(MotionFilm snip_files snip_link snip_settings snip_ui d3d11 dcomp dwmapi dxgi gdi32 ole32 oleaut32 shell32 uiautomationcore uxtheme windowscodecs)

# A series into a folder, with everything that can come between.
snip_add_probe(SeriesJourney snip_files snip_link dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)

# The toolbar and its menus, and everything with the keyboard alone.
snip_add_probe(ToolbarJourney snip_files snip_link snip_settings dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)

# The settings with the mouse, and pictures of all our windows in every look that Windows can have.
snip_add_probe(LooksJourney snip_files snip_link snip_settings dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)

# Two screens at different scalings. The second one has to be there.
snip_add_probe(ScreensJourney snip_files snip_link snip_recorder snip_settings d3d11 dcomp dwmapi dxgi gdi32 ole32 oleaut32 shcore shell32 uiautomationcore windowscodecs)

# Many hours of use in a quarter of an hour, and what the program holds on to after them.
snip_add_probe(LongJourney snip_files snip_link dwmapi gdi32 ole32 oleaut32 psapi shell32 uiautomationcore windowscodecs)

# What happens while a program that runs as administrator is in front.
snip_add_probe(AdministratorJourney snip_files snip_link advapi32 dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)

# The installed program on the PC of somebody who has agreed to it. Stops when somebody comes and puts everything
# back as it was.
snip_add_probe(LiveJourney snip_files snip_link snip_settings advapi32 dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs wtsapi32)

# How Windows' own notification and snipping bar answer the mouse, in pictures. Refuses to start where
# somebody works.
snip_add_probe(WindowsPress snip_files d3d11 dwmapi dxgi gdi32 ole32 oleaut32 shell32 uiautomationcore windowsapp windowscodecs)

# The same for our own card, whose windows are in every picture here.
snip_add_probe(CardPress snip_files snip_ui advapi32 d3d11 dwmapi dxgi gdi32 ole32 oleaut32 shell32 uiautomationcore windowscodecs)
target_sources(CardPress PRIVATE InPictures.cpp ../src/app/Shell.cpp)
