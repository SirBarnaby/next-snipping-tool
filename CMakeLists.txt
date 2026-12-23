cmake_minimum_required(VERSION 3.24)
project(SnippingTool VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The app needs Visual Studio 2022 C++ Build Tools, see docs/building.md. Other compilers build
# the parts without Windows headers and their tests, which gives a second opinion on them.
if(MSVC)
  enable_language(RC)
endif()

# Every target links this, so the app, tests and probes share one set of flags.
add_library(snip_options INTERFACE)
if(WIN32)
  target_compile_definitions(snip_options INTERFACE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WINVER=0x0A00 _WIN32_WINNT=0x0A00
    # Windows 10 2004, so calls that need a later Windows don't compile.
    NTDDI_VERSION=0x0A000008)
endif()
if(MSVC)
  target_compile_options(snip_options INTERFACE /W4 /WX /permissive- /utf-8 /EHsc /Zc:__cplusplus /MP)
  target_link_options(snip_options INTERFACE /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA)
else()
  target_compile_options(snip_options INTERFACE -Wall -Wextra -Wconversion -Wshadow -Werror
    # GCC takes an empty std::optional for a mistake when it optimizes.
    $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>)
endif()

add_library(snip_core STATIC
  src/core/Card.cpp
  src/core/Image.cpp
  src/core/Saving.cpp
  src/core/Settings.cpp
  src/core/SnipKeys.cpp
  src/text/Text.cpp
  src/theme/AccentLine.cpp
  src/ui/PanelLayout.cpp
  src/ui/PreviewLayout.cpp
  src/ui/ToolbarLayout.cpp)
target_include_directories(snip_core PUBLIC src)
target_link_libraries(snip_core PUBLIC snip_options)

# The recorder without its windows: what turns pictures into a GIF.
find_package(Threads REQUIRED)
add_library(snip_recorder STATIC
  src/recorder/BarControl.cpp
  src/recorder/BarLayout.cpp
  src/recorder/Clip.cpp
  src/recorder/ClipWriter.cpp
  src/recorder/EditHistory.cpp
  src/recorder/FrameClock.cpp
  src/recorder/FrameRenderer.cpp
  src/recorder/LineLayout.cpp
  src/recorder/Mask.cpp
  src/recorder/PictureStore.cpp
  src/recorder/PixelPacker.cpp
  src/recorder/Pointer.cpp
  src/recorder/PointerTracker.cpp
  src/recorder/Recorder.cpp
  src/recorder/RecordingControl.cpp
  src/recorder/RecordingPipeline.cpp
  src/recorder/Resizer.cpp
  src/recorder/gif/ColorCounter.cpp
  src/recorder/gif/ColorReducer.cpp
  src/recorder/gif/ColorTable.cpp
  src/recorder/gif/EncodingThreads.cpp
  src/recorder/gif/FrameEncoder.cpp
  src/recorder/gif/FramePainter.cpp
  src/recorder/gif/GifEncoder.cpp
  src/recorder/gif/GifFormat.cpp
  src/recorder/gif/GifRepair.cpp
  src/recorder/gif/LzwPacker.cpp
  src/recorder/gif/NearestColors.cpp
  src/recorder/gif/Picture.cpp)
target_link_libraries(snip_recorder PUBLIC snip_core Threads::Threads)

if(MSVC)
  # What needs Windows but no window of its own: handles, the graphics chip and the screen.
  add_library(snip_screen STATIC
    src/capture/Duplication.cpp
    src/capture/GdiPicture.cpp
    src/capture/Screen.cpp
    src/capture/ScreenCapture.cpp
    src/capture/ScreenPicture.cpp
    src/graphics/Device.cpp
    src/win/OutOfPictures.cpp)
  target_link_libraries(snip_screen PUBLIC snip_core d3d11 dxgi gdi32 user32 winmm)

  # What the user has chosen, kept in the registry.
  add_library(snip_settings STATIC src/settings/SettingsStore.cpp)
  target_link_libraries(snip_settings PUBLIC snip_core advapi32)

  # What the app draws.
  add_library(snip_ui STATIC src/ui/Canvas.cpp src/ui/Paint.cpp)
  target_link_libraries(snip_ui PUBLIC snip_core d2d1 dwrite)

  # The shortcut and the keys while an area is chosen.
  add_library(snip_keys STATIC src/keys/KeyListener.cpp)
  target_link_libraries(snip_keys PUBLIC snip_core user32)

  # The recorder with its files and the screen.
  target_sources(snip_recorder PRIVATE
    src/recorder/BarPaint.cpp
    src/recorder/ForbiddenWindows.cpp
    src/recorder/KeepAwake.cpp
    src/recorder/NoticeWindow.cpp
    src/recorder/RecorderBar.cpp
    src/recorder/RecordingFiles.cpp
    src/recorder/RecordingSession.cpp
    src/recorder/ScreenFollower.cpp)
  target_link_libraries(snip_recorder PUBLIC snip_screen snip_ui comctl32 dwmapi wtsapi32)
endif()

enable_testing()
add_subdirectory(tests)
if(MSVC)
  add_subdirectory(probes)
endif()
