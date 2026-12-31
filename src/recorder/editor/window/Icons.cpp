#include "recorder/editor/window/Icons.h"

namespace snip::recorder::editor {
namespace {

constexpr wchar_t Bucket[] = L"F0 M6.5,1.8 L12.7,8 L6.5,14.2 L0.3,8 Z M6.5,3.2 L2.2,7.5 H10.8 Z "
                             L"M13.8,9.8 C13.8,9.8 15.6,12.2 15.6,13.3 A1.8,1.8 0 1 1 12,13.3 C12,12.2 13.8,9.8 13.8,9.8 Z";
constexpr wchar_t Arrow[] = L"M13.3,2 H7 V1 H15 V9 H14 V2.7 L2.35,14.35 L1.65,13.65 Z";
constexpr wchar_t Line[] = L"M1.65,13.65 L13.65,1.65 L14.35,2.35 L2.35,14.35 Z";
constexpr wchar_t Number[] = L"F0 M8,1 A7,7 0 1 1 8,15 A7,7 0 1 1 8,1 Z M8,2 A6,6 0 1 1 8,14 A6,6 0 1 1 8,2 Z "
                             L"M7.8,4.5 H8.8 V11.5 H7.8 V5.9 L6.2,6.9 V5.7 Z";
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
        case Command::SaveAs: return {.letter = 0xE792};
        case Command::Save: return {.letter = 0xE74E};
        default: return {};
    }
}

Icon iconOf(Tool tool) noexcept {
    switch (tool) {
        case Tool::Select: return {.letter = 0xE8B0};
        case Tool::Hand: return {.letter = 0xE759};
        case Tool::Zoom: return {.letter = 0xE71E};
        case Tool::PickColor: return {.letter = 0xEF3C};
        case Tool::Crop: return {.letter = 0xE7A8};
        case Tool::Freeze: return {.letter = 0xE72E};
        case Tool::Blur: return {.letter = 0xEB42};
        case Tool::Words: return {.letter = 0xE8D2};
        case Tool::Pen: return {.letter = 0xE76D};
        case Tool::Highlighter: return {.letter = 0xE7E6};
        case Tool::Line: return {.drawing = Line};
        case Tool::Arrow: return {.drawing = Arrow};
        case Tool::Box: return {.letter = 0xE739};
        case Tool::Ellipse: return {.letter = 0xEA3A};
        case Tool::Step: return {.drawing = Number};
        case Tool::Fill: break;
    }
    return {.drawing = Bucket};
}

std::wstring markupOf(const Icon& icon, int size) {
    const std::wstring side = std::to_wstring(size);
    if (icon.drawing) {
        return L"<PathIcon Width=\"" + side + L"\" Height=\"" + side + L"\" Data=\"" + icon.drawing + L"\"/>";
    }
    return L"<FontIcon Glyph=\"" + std::wstring(1, icon.letter) + L"\" FontSize=\"" + side + L"\" IsTextScaleFactorEnabled=\"False\"/>";
}

xaml::Controls::IconElement elementOf(const Icon& icon) {
    constexpr wchar_t Around[] = L"<Grid xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">";
    const auto grid = xaml::Markup::XamlReader::Load(Around + markupOf(icon) + L"</Grid>").as<xaml::Controls::Grid>();
    const auto element = grid.Children().GetAt(0).as<xaml::Controls::IconElement>();
    grid.Children().Clear();  // it has one place at a time
    return element;
}

}  // namespace snip::recorder::editor
