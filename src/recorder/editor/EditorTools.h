#pragma once

#include "editing/Settings.h"
#include "editing/Tools.h"

#include <cstdint>

// What there is to do in the frame editor.
namespace snip::recorder::editor {

using editing::CommandLook;
using editing::KeyPress;
using editing::KeptPicture;
using editing::Limits;
using editing::NoColor;
using editing::Setting;
using editing::Tool;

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
    AddPicture,  // another one, over the GIF
    CopyGif,
    SaveFrame,
    SaveAs,
    Save,
};

}  // namespace snip::recorder::editor
