#pragma once

#include "recorder/ColorChoice.h"

#include <cstdint>
#include <string>

// What there is to do in the frame editor.
namespace snip::recorder::editor {

// What a click or a drag on the picture does.
enum class Tool : std::uint8_t {
    Select,
    Hand,       // moves the picture around
    Zoom,
    PickColor,
    Crop,       // shows all that was recorded meanwhile
    Freeze,
    Blur,
    Fill,
    // These put something over the pictures, see MarkDesk
    Words,
    Pen,
    Highlighter,
    Line,
    Arrow,
    Box,
    Ellipse,
    Step,  // numbers
};

enum class Command : std::uint8_t {
    Undo,
    Redo,
    // For the chosen frames
    Cut,
    Copy,
    Paste,
    Duplicate,
    Delete,
    DeleteBefore,
    DeleteAfter,
    // For all of them, or those that are chosen if there are several
    Reverse,
    AddReversed,
    // For all of them
    DeleteEveryOther,
    DeleteUnchanged,
    SelectAll,
    PlayBackAndForth,
    ShowPointer,
    ShowChanges,
    // Beside a setting or a tool
    KeepShape,     // width and height change together
    Sharp,         // bigger, every pixel stays a square
    OnlyChosen,    // what the tool does is for the chosen frames, and not for the whole GIF
    ResetPicture,  // brightness and what goes with it
    ApplyCrop,
    CancelCrop,
    // For the chosen marks
    CutMarks,
    CopyMarks,
    PasteMarks,
    DuplicateMarks,
    DeleteMarks,
    ToFront,
    ToBack,
    ShowInAll,     // frames
    ShowInChosen,  // and in no others
    // Playing
    FirstFrame,
    PreviousFrame,
    Play,
    NextFrame,
    LastFrame,
    // Up to the window
    CopyGif,
    SaveFrame,
    SaveAs,
    Save,
};

// How a command or a tool looks at the moment.
struct CommandLook {
    std::wstring words;  // on a button that has any
    std::wstring name;   // all of it: in a menu, in its tooltip and for Narrator
    bool isOn = false;   // if not, it can't be used now
    bool isChecked = false;
};

// Everything that is a number, or one of a few choices.
enum class Setting : std::uint8_t {
    Delay,  // of the chosen frames, in hundredths of a second
    Rate,   // frames per second
    Speed,  // in percent. As it was recorded is 100
    Repeats,  // 0 is forever
    Width,
    Height,
    Scale,
    Colors,  // see ColorMode
    MostColors,
    Dithering,  // see the enum of that name
    DitheringAmount,
    IgnoredChanges,
    Brightness,
    Contrast,
    Saturation,
    CropLeft,  // these are in pixels of the recorded picture
    CropTop,
    CropWidth,
    CropHeight,
    Brush,
    KeptPicture,  // see the enum of that name
    Color,  // these are for marks, and the first one is for Fill too. As 0xRRGGBB
    Ground,  // what a box is filled with, or words stand on. NoColor for none
    Thickness,
    TextSize,
    Opacity,
    Corner,
    MarkPlace,  // has no value. It makes one step of several nudges
};

inline constexpr std::int32_t NoColor = -1;

// What Freeze keeps in the chosen frames.
enum class KeptPicture : std::uint8_t {
    Before,  // the frame before them
    Shown,
};

struct Limits {
    std::int32_t least = 0;
    std::int32_t most = 0;
};

}  // namespace snip::recorder::editor
