cmake_minimum_required(VERSION 3.24)
project(SnippingTool VERSION 1.3.0 LANGUAGES CXX)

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
  target_compile_options(snip_options INTERFACE /W4 /WX
    /w44505  # a function that nothing calls, such as a test that main() forgets
    /permissive- /utf-8 /EHsc /Zc:__cplusplus /MP)
  target_link_options(snip_options INTERFACE /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA)
else()
  target_compile_options(snip_options INTERFACE -Wall -Wextra -Wconversion -Wshadow -Werror
    # A member that is left out has its default value, which is what it has one for.
    -Wno-missing-field-initializers
    # GCC takes an empty std::optional for a mistake when it optimizes.
    $<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>)
endif()

# Everything with Microsoft's address checker, which finds memory that is used wrongly while the tests
# run. Needs its part of the Build Tools ("C++ AddressSanitizer").
option(SNIP_CHECK_ADDRESSES "Build with Microsoft's address checker" OFF)
if(MSVC AND SNIP_CHECK_ADDRESSES)
  get_filename_component(SNIP_COMPILER_FOLDER "${CMAKE_CXX_COMPILER}" DIRECTORY)
  set(SNIP_CHECKER "${SNIP_COMPILER_FOLDER}/clang_rt.asan_dynamic-x86_64.dll")
  if(NOT EXISTS "${SNIP_CHECKER}")
    message(FATAL_ERROR "The address checker isn't there: ${SNIP_CHECKER}")
  endif()
  # It can't be together with these two, which CMake sets by itself for Debug.
  string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
  foreach(kind EXE SHARED)
    foreach(config DEBUG RELWITHDEBINFO)
      string(REGEX REPLACE "/INCREMENTAL(:YES)?" "/INCREMENTAL:NO" CMAKE_${kind}_LINKER_FLAGS_${config}
        "${CMAKE_${kind}_LINKER_FLAGS_${config}}")
    endforeach()
  endforeach()
  target_compile_options(snip_options INTERFACE /fsanitize=address /Zi)
  target_link_options(snip_options INTERFACE /DEBUG /INCREMENTAL:NO)
  # Every program needs this beside it, also those that a test starts.
  function(snip_bring_checker target)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SNIP_CHECKER}" "$<TARGET_FILE_DIR:${target}>")
  endfunction()
else()
  function(snip_bring_checker)
  endfunction()
endif()

add_library(snip_core STATIC
  src/core/Blur.cpp
  src/core/Card.cpp
  src/core/CardSway.cpp
  src/core/Choosing.cpp
  src/core/CropFrame.cpp
  src/core/FileNames.cpp
  src/core/Freeform.cpp
  src/core/Hints.cpp
  src/core/Image.cpp
  src/core/KeptRecordings.cpp
  src/core/Panel.cpp
  src/core/PinShape.cpp
  src/core/PreviewStay.cpp
  src/core/RecentSnips.cpp
  src/core/Saving.cpp
  src/core/Settings.cpp
  src/core/Shadow.cpp
  src/core/Shortcut.cpp
  src/core/SnipKeys.cpp
  src/core/SnipMenu.cpp
  src/core/StartOrder.cpp
  src/core/TrayMenu.cpp
  src/core/ViewMenus.cpp
  src/core/WaitingNote.cpp
  src/draw/DrawCommands.cpp
  src/draw/DrawLife.cpp
  src/draw/DrawModel.cpp
  src/draw/Drawing.cpp
  src/draw/NewSnip.cpp
  src/draw/Pictures.cpp
  src/draw/Sheet.cpp
  src/draw/StoredTools.cpp
  src/editing/AddedPicture.cpp
  src/editing/Framing.cpp
  src/editing/Keys.cpp
  src/editing/Magnified.cpp
  src/editing/MarkLooks.cpp
  src/editing/Places.cpp
  src/editing/Settings.cpp
  src/editing/Sizes.cpp
  src/editing/Tools.cpp
  src/link/Message.cpp
  src/marks/Grip.cpp
  src/marks/Mark.cpp
  src/marks/MarkHand.cpp
  src/marks/MarkName.cpp
  src/marks/MarkPicture.cpp
  src/recorder/Resizer.cpp
  src/settings/PageRows.cpp
  src/text/Text.cpp
  src/theme/AccentLine.cpp
  src/theme/Motion.cpp
  src/theme/WindowsEdge.cpp
  src/ui/HelpLayout.cpp
  src/ui/PanelLayout.cpp
  src/ui/PreviewLayout.cpp
  src/ui/TipLayout.cpp
  src/ui/ToolbarLayout.cpp
  src/view/SnipScene.cpp)
target_include_directories(snip_core PUBLIC src)
target_link_libraries(snip_core PUBLIC snip_options)

if(MSVC)
  # What needs Windows but no window of its own: handles, the graphics chip and the screen.
  add_library(snip_screen STATIC
    src/capture/Duplication.cpp
    src/capture/GdiPicture.cpp
    src/capture/Screen.cpp
    src/capture/ScreenCapture.cpp
    src/capture/ScreenPicture.cpp
    src/capture/Screens.cpp
    src/graphics/Composition.cpp
    src/graphics/Device.cpp
    src/graphics/Turner.cpp
    src/view/ScreenLayers.cpp
    src/view/Shot.cpp
    src/view/SnipPicture.cpp
    src/win/Alarm.cpp
    src/win/Inbox.cpp
    src/win/OutOfPictures.cpp
    src/win/Redraws.cpp
    src/win/SeenWatch.cpp
    src/win/SnipWindows.cpp)
  target_link_libraries(snip_screen PUBLIC snip_core d2d1 d3d11 dcomp dwmapi dxgi gdi32 shcore user32 winmm wtsapi32)

  # What the user has chosen, in the app and in Windows.
  add_library(snip_settings STATIC
    src/settings/SettingsStore.cpp
    src/win/CrossPointer.cpp
    src/win/Registry.cpp
    src/win/WindowsLook.cpp)
  target_link_libraries(snip_settings PUBLIC snip_core advapi32 gdi32 user32)

  # Snips and GIFs on disk.
  add_library(snip_files STATIC src/files/Disk.cpp src/files/GivenCopies.cpp src/files/Jpg.cpp src/files/Png.cpp src/files/SnipFiles.cpp)
  target_link_libraries(snip_files PUBLIC snip_core ole32 windowscodecs)

  # Snips and GIFs on the clipboard.
  add_library(snip_clipboard STATIC src/clipboard/Clipboard.cpp)
  target_link_libraries(snip_clipboard PUBLIC snip_core snip_files shell32 user32)

  # What is written on a snip, read by Windows itself.
  add_library(snip_reader STATIC src/reader/TextReader.cpp)
  target_link_libraries(snip_reader PUBLIC snip_core ole32 windowscodecs windowsapp)

  # How the app, the settings window and the GIF editor talk to each other.
  add_library(snip_link STATIC src/link/Link.cpp)
  target_link_libraries(snip_link PUBLIC snip_core user32)

  # What the app draws.
  add_library(snip_ui STATIC src/ui/Canvas.cpp src/ui/Paint.cpp src/ui/Painter.cpp src/ui/LeavingPins.cpp src/ui/PictureWindow.cpp src/ui/PinFace.cpp src/ui/PinHint.cpp src/ui/PinShadow.cpp src/ui/PinWindow.cpp src/ui/PreviewWindow.cpp src/ui/Sample.cpp src/ui/SwayWindow.cpp
    src/ui/Tips.cpp src/ui/WindowAutomation.cpp)
  target_link_libraries(snip_ui PUBLIC snip_screen snip_settings comctl32 d2d1 dwmapi dwrite ole32 oleaut32 shcore uiautomationcore uxtheme
    windowscodecs)

  # The dimmed screen on which an area is chosen.
  add_library(snip_view STATIC src/view/SnipView.cpp)
  target_link_libraries(snip_view PUBLIC snip_ui)

  # Windows' own controls in a window of ours. Whatever uses it needs snip_use_controls.
  add_library(snip_controls STATIC
    src/controls/ControlsWindow.cpp
    src/controls/CropFrameView.cpp
    src/controls/SaveQuestion.cpp
    src/controls/TitleStrip.cpp)
  target_link_libraries(snip_controls PUBLIC snip_settings dwmapi shcore shell32 user32 windowsapp)
  # These headers take most of the build otherwise.
  target_precompile_headers(snip_controls PRIVATE src/controls/Xaml.h)
  function(snip_use_controls target)
    target_link_libraries(${target} PRIVATE snip_controls)
    target_sources(${target} PRIVATE ${PROJECT_SOURCE_DIR}/src/controls/Controls.manifest)
  endfunction()

  # What a person puts on a snip or a GIF, painted, and over it while it is being made.
  add_library(snip_marks STATIC src/marks/InkStrokes.cpp src/marks/MarkLayer.cpp src/marks/MarkPainter.cpp)
  target_link_libraries(snip_marks PUBLIC snip_controls snip_ui d2d1 d3d11 dxgi ole32 windowsapp)
  target_precompile_headers(snip_marks PRIVATE src/controls/Xaml.h)

  # What the windows for editing a GIF and for drawing on a snip have in common.
  add_library(snip_editing STATIC
    src/editing/window/ColorBox.cpp
    src/editing/window/Common.cpp
    src/editing/window/Dense.cpp
    src/editing/window/Icons.cpp
    src/editing/window/Markup.cpp
    src/editing/window/PictureRoom.cpp
    src/editing/window/Rows.cpp
    src/editing/window/SettingBoxes.cpp
    src/editing/window/ToolOptions.cpp)
  target_link_libraries(snip_editing PUBLIC snip_controls snip_marks)
  target_precompile_headers(snip_editing PRIVATE src/controls/Xaml.h)

  # The settings window. It runs in a process of its own.
  add_library(snip_settings_window STATIC src/settings/SettingsWindow.cpp)
  target_link_libraries(snip_settings_window PUBLIC snip_controls snip_ui)
  target_precompile_headers(snip_settings_window PRIVATE src/controls/Xaml.h)
  target_compile_definitions(snip_settings_window PUBLIC SNIP_VERSION="${PROJECT_VERSION}")

  # The window for drawing on a snip. It runs in a process of its own too.
  add_library(snip_draw STATIC
    src/draw/CopiedSign.cpp
    src/draw/CropCorners.cpp
    src/draw/DrawWindow.cpp
    src/draw/EasyFace.cpp
    src/draw/EasyMarkup.cpp
    src/draw/EasyPens.cpp
    src/draw/InkPaper.cpp
    src/draw/Menus.cpp
    src/draw/ProFace.cpp
    src/draw/ProMarkup.cpp
    src/draw/ProOptions.cpp
    src/draw/SheetPainter.cpp
    src/draw/SheetView.cpp)
  target_link_libraries(snip_draw PUBLIC snip_editing)
  target_precompile_headers(snip_draw PRIVATE src/controls/Xaml.h)

  # The shortcut and the keys while an area is chosen.
  add_library(snip_keys STATIC 
    src/keys/HotKey.cpp
    src/keys/KeyChooser.cpp
    src/keys/KeyEvents.cpp
    src/keys/KeyListener.cpp)
  target_link_libraries(snip_keys PUBLIC snip_core user32)

  # What the main program is made of, apart from its main().
  add_library(snip_app STATIC
    src/app/App.cpp
    src/app/ChoosePlace.cpp
    src/app/Giving.cpp
    src/app/GivingLife.cpp
    src/app/HandOver.cpp
    src/app/Menu.cpp
    src/app/PictureFormats.cpp
    src/app/Pins.cpp
    src/app/Program.cpp
    src/app/RecorderSide.cpp
    src/app/Removal.cpp
    src/app/Session.cpp
    src/app/Shell.cpp
    src/app/Shortcuts.cpp
    src/app/SmallPictures.cpp
    src/app/ShownGif.cpp
    src/app/SnipSide.cpp
    src/app/Sounds.cpp
    src/app/TrayIcon.cpp)
  target_link_libraries(snip_app PUBLIC
    snip_clipboard snip_draw snip_files snip_keys snip_link snip_reader snip_recorder snip_settings snip_settings_window snip_ui
    snip_view
    advapi32 ole32 shell32 user32 windowscodecs winmm wtsapi32)

  # The program. Its name for people stands in the text file and nowhere else.
  file(STRINGS src/text/English.inc SNIP_APP_NAME REGEX "^SNIP_TEXT\\(AppName,")
  string(REGEX REPLACE "^[^\"]*\"([^\"]+)\".*$" "\\1" SNIP_APP_NAME "${SNIP_APP_NAME}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/text/English.inc)
  configure_file(src/app/App.rc.in App.rc @ONLY)
  add_executable(Snipping WIN32 src/app/Main.cpp ${CMAKE_CURRENT_BINARY_DIR}/App.rc)
  target_link_libraries(Snipping PRIVATE snip_app snip_editor)
  snip_bring_checker(Snipping)
  snip_use_controls(Snipping)
endif()

add_subdirectory(src/recorder)

enable_testing()
add_subdirectory(tests)
if(MSVC)
  add_subdirectory(probes)
  add_subdirectory(setup)
endif()
