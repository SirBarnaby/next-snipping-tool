#include "marks/MarkName.h"

#include "marks/MarkHand.h"
#include "text/Text.h"

#include <variant>

namespace snip::marks {
namespace {

Text kindOf(const Mark& mark) noexcept {
    switch (toolOf(mark)) {
        case Tool::Words: return Text::TextTool;
        case Tool::Highlighter: return Text::HighlighterTool;
        case Tool::Line: return Text::LineTool;
        case Tool::Arrow: return Text::ArrowTool;
        case Tool::Box: return Text::BoxTool;
        case Tool::Ellipse: return Text::CircleTool;
        case Tool::Step: return Text::NumbersTool;
        case Tool::Blur: return Text::BlurTool;
        case Tool::Dim: return Text::DimTool;
        case Tool::Photo: return Text::AddedPicture;
        default: return Text::PenTool;
    }
}

}  // namespace

std::wstring nameOf(const Mark& mark, bool withWords) {
    const Rect frame = frameOf(mark);
    const auto* const words = withWords ? std::get_if<Words>(&mark.what) : nullptr;
    const auto* const step = std::get_if<Step>(&mark.what);
    const std::wstring what = words ? words->text : step ? std::to_wstring(step->number) : std::wstring{};
    const std::wstring kind(text(kindOf(mark)));
    return text(Text::MarkName, {what.empty() ? kind : text(Text::MarkAndWords, {kind, what}), std::to_wstring(frame.left), std::to_wstring(frame.top)});
}

}  // namespace snip::marks
