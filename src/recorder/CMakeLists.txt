# The recorder without its windows: what turns pictures into a GIF.
find_package(Threads REQUIRED)
add_library(snip_recorder STATIC
  BarControl.cpp
  BarLayout.cpp
  Clip.cpp
  ClipWriter.cpp
  EditHistory.cpp
  FrameClock.cpp
  FrameRenderer.cpp
  LineLayout.cpp
  Mask.cpp
  PictureStore.cpp
  PixelPacker.cpp
  Pointer.cpp
  PointerTracker.cpp
  Recorder.cpp
  RecordingControl.cpp
  RecordingPipeline.cpp
  TileLists.cpp
  Tiles.cpp
  Tone.cpp
  editor/EditorKeys.cpp
  editor/EditorLife.cpp
  editor/EditorModel.cpp
  editor/FinishedGif.cpp
  editor/EditorWords.cpp
  editor/FrameSizes.cpp
  editor/HandOver.cpp
  editor/MarkDesk.cpp
  editor/PictureMaker.cpp
  editor/Places.cpp
  editor/Player.cpp
  editor/SaveDesk.cpp
  editor/VideoDesk.cpp
  gif/ColorCounter.cpp
  gif/ColorReducer.cpp
  gif/ColorTable.cpp
  gif/EncodingThreads.cpp
  gif/FrameEncoder.cpp
  gif/FramePainter.cpp
  gif/GifEncoder.cpp
  gif/GifFormat.cpp
  gif/GifRepair.cpp
  gif/LzwPacker.cpp
  gif/NearestColors.cpp
  gif/OneFrame.cpp
  gif/Palette.cpp
  gif/Picture.cpp
  video/VideoPicture.cpp)
target_link_libraries(snip_recorder PUBLIC snip_core Threads::Threads)

# With its files, the screen and the bar.
if(MSVC)
  target_sources(snip_recorder PRIVATE
    BarPaint.cpp
    ForbiddenWindows.cpp
    KeepAwake.cpp
    NoticeWindow.cpp
    PlayingGif.cpp
    RecorderBar.cpp
    RecordingFiles.cpp
    RecordingSession.cpp
    Recordings.cpp
    ScreenFollower.cpp
    editor/AppLink.cpp
    editor/GifClip.cpp
    editor/SharedRecording.cpp
    gif/GifFrames.cpp
    video/VideoFile.cpp)
  target_link_libraries(snip_recorder PUBLIC snip_files snip_link snip_screen snip_settings snip_ui dwmapi ole32 propsys shlwapi uiautomationcore windowscodecs wtsapi32)
  # Some editions of Windows come without these two, and the app has to start there too.
  target_link_libraries(snip_recorder PUBLIC mfplat mfreadwrite mfuuid delayimp)
  target_link_options(snip_recorder PUBLIC /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll
    /IGNORE:4199)  # a program that never writes a video

  # The editor's window. A program with it also needs snip_use_controls().
  add_library(snip_editor STATIC
    editor/window/EditorWindow.cpp
    editor/window/FrameMenu.cpp
    editor/window/FrameStrip.cpp
    editor/window/GifOptions.cpp
    editor/window/Icons.cpp
    editor/window/Markup.cpp
    editor/window/OpeningWindow.cpp
    editor/window/PictureView.cpp
    editor/window/RunEditor.cpp)
  target_link_libraries(snip_editor PUBLIC snip_recorder snip_editing snip_app)
  target_precompile_headers(snip_editor PRIVATE ../controls/Xaml.h)
endif()
