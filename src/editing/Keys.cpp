#include "editing/Keys.h"

#include "core/Keys.h"
#include "text/Text.h"

namespace snip::editing {
namespace {

std::wstring nameOf(int key) {
    switch (key) {
        case Backspace: return std::wstring(text(Text::BackspaceKey));
        case key::Enter: return std::wstring(text(Text::EnterKey));
        case key::Escape: return std::wstring(text(Text::EscKey));
        case key::Space: return std::wstring(text(Text::SpaceKey));
        case key::End: return std::wstring(text(Text::EndKey));
        case key::Home: return std::wstring(text(Text::HomeKey));
        case key::Left: return std::wstring(text(Text::LeftKey));
        case key::Right: return std::wstring(text(Text::RightKey));
        case key::Delete: return std::wstring(text(Text::DeleteKey));
        default: return {static_cast<wchar_t>(key)};
    }
}

}  // namespace

std::wstring wordsOf(const KeyPress& press) {
    const std::wstring plain = press.shift ? text(Text::ShiftKey, {nameOf(press.key)}) : nameOf(press.key);
    return press.ctrl ? text(Text::CtrlKey, {plain}) : plain;
}

std::wstring tipWords(const std::wstring& name, const std::wstring& keys) {
    return keys.empty() ? name : text(Text::TooltipWithShortcut, {name, keys});
}

}  // namespace snip::editing
