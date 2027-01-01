#include "editing/window/Icons.h"

namespace snip::editing {
namespace {

constexpr wchar_t Bucket[] = L"F0 M6.5,1.8 L12.7,8 L6.5,14.2 L0.3,8 Z M6.5,3.2 L2.2,7.5 H10.8 Z "
                             L"M13.8,9.8 C13.8,9.8 15.6,12.2 15.6,13.3 A1.8,1.8 0 1 1 12,13.3 C12,12.2 13.8,9.8 13.8,9.8 Z";
constexpr wchar_t Arrow[] = L"M13.3,2 H7 V1 H15 V9 H14 V2.7 L2.35,14.35 L1.65,13.65 Z";
constexpr wchar_t Line[] = L"M1.65,13.65 L13.65,1.65 L14.35,2.35 L2.35,14.35 Z";
constexpr wchar_t Number[] = L"F0 M8,1 A7,7 0 1 1 8,15 A7,7 0 1 1 8,1 Z M8,2 A6,6 0 1 1 8,14 A6,6 0 1 1 8,2 Z "
                             L"M7.8,4.5 H8.8 V11.5 H7.8 V5.9 L6.2,6.9 V5.7 Z";
// A bright place in a dark picture.
constexpr wchar_t Dimmed[] = L"F0 M1,2 H15 V14 H1 Z M4,5 V11 H12 V5 Z";

}  // namespace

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
        case Tool::Dim: return {.drawing = Dimmed};
        case Tool::Eraser: return {.letter = 0xE75C};
        case Tool::Ruler: return {.letter = 0xED5E};
        case Tool::Photo: return {.letter = 0xE91B};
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

}  // namespace snip::editing
