#pragma once

#include "recorder/editor/EditorTools.h"

#include <span>
#include <string>

// What the editor's window is made of, in the language of Windows' own controls. Only so do their
// colors follow light, dark and high contrast. The words come from the shared text.
namespace snip::recorder::editor {

// Those that have a button, a switch or a box, by the name that it has in the markup.
struct CommandPart {
    Command command{};
    const wchar_t* name = nullptr;
};
struct ToolPart {
    Tool tool{};
    const wchar_t* name = nullptr;
};
[[nodiscard]] std::span<const CommandPart> commandParts() noexcept;
[[nodiscard]] std::span<const ToolPart> toolParts() noexcept;

// How a setting can be changed. Each part that it has is named after it, and so is the text beside it:
// Rate, RateSlider, RateList, RateLabel.
enum class SettingKind {
    Box,
    BoxWithList,  // of the usual values
    Slider,       // and a box
    List,         // of all there are
};
struct SettingPart {
    Setting setting{};
    const wchar_t* name = nullptr;
    SettingKind kind{};
    int width = 0;  // of its box or list. 0 if it takes all the room
};
[[nodiscard]] std::span<const SettingPart> settingParts() noexcept;

// The parts of the panel that can be closed: TimeHeader, TimeArrow, TimeWords and TimeRows.
inline constexpr const wchar_t* Groups[] = {L"Time", L"Size", L"Colors", L"Picture"};

[[nodiscard]] std::wstring windowMarkup();

}  // namespace snip::recorder::editor
