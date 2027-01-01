#include "recorder/editor/window/Icons.h"

namespace snip::recorder::editor {
namespace {

// Two frames, and one between them that goes.
constexpr wchar_t EveryOther[] = L"F0 M1,3 H5 V13 H1 Z M2,4 V12 H4 V4 Z M11,3 H15 V13 H11 Z M12,4 V12 H14 V4 Z "
                                 L"M7.5,3 H8.5 V5 H7.5 Z M7.5,7 H8.5 V9 H7.5 Z M7.5,11 H8.5 V13 H7.5 Z";

}  // namespace

Icon iconOf(Command command) noexcept {
    switch (command) {
        case Command::Undo: return {.letter = 0xE7A7};
        case Command::Redo: return {.letter = 0xE7A6};
        case Command::Cut:
        case Command::CutMarks: return {.letter = 0xE8C6};
        case Command::Copy:
        case Command::CopyMarks:
        case Command::CopyGif: return {.letter = 0xE8C8};
        case Command::Paste:
        case Command::PasteMarks: return {.letter = 0xE77F};
        case Command::Duplicate:
        case Command::DuplicateMarks: return {.letter = 0xF5ED};
        case Command::Delete:
        case Command::DeleteMarks: return {.letter = 0xE74D};
        case Command::DeleteEveryOther: return {.drawing = EveryOther};
        case Command::Reverse: return {.letter = 0xE8AB};
        case Command::PlayBackAndForth:
        case Command::AddReversed: return {.letter = 0xE8EE};
        case Command::ShowChanges: return {.letter = 0xE890};
        case Command::ShowPointer: return {.letter = 0xE8B0};
        case Command::KeepShape: return {.letter = 0xE71B};
        case Command::SelectAll: return {.letter = 0xE8B3};
        case Command::ApplyCrop: return {.letter = 0xE73E};
        case Command::CancelCrop: return {.letter = 0xE711};
        case Command::FirstFrame: return {.letter = 0xE892};
        case Command::PreviousFrame: return {.letter = 0xE76B};
        case Command::Play: return {.letter = 0xE768};
        case Command::NextFrame: return {.letter = 0xE76C};
        case Command::LastFrame: return {.letter = 0xE893};
        case Command::SaveFrame: return {.letter = 0xE8B9};
        case Command::AddPicture: return {.letter = 0xE91B};
        case Command::SaveAs: return {.letter = 0xE792};
        case Command::Save: return {.letter = 0xE74E};
        default: return {};
    }
}

}  // namespace snip::recorder::editor
