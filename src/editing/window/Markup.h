#pragma once

#include "editing/Settings.h"
#include "editing/Tools.h"
#include "editing/window/Icons.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

// What the windows of both editors are made of, in the language of Windows' own controls. Only so do their
// colors follow light, dark and high contrast. The words come from the shared text.
namespace snip::editing {

// A tool that has a button, by the name that it has in the markup.
struct ToolPart {
    Tool tool{};
    const wchar_t* name = nullptr;
};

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
    bool hasUnit = false;    // says after the number that it is in pixels
    int mostOnSlider = 0;    // if its box can go further
};

// How wide the box of a setting is.
inline constexpr int Short = 74;  // for a number and its unit
inline constexpr int Number = 52;

namespace markup {

using View = std::wstring_view;

// ---- Buttons ----

enum class Shows { Icon, IconAndWords, Words };

[[nodiscard]] std::wstring named(View name);
// `kind` is Button or ToggleButton. Its words are named after it, SaveWords.
[[nodiscard]] std::wstring button(View kind, View name, const Icon& icon, Shows shows, View more = {});
// Goes through its buttons with the arrow keys, and is one stop for Tab.
[[nodiscard]] std::wstring bar(View inside, View more = {});
extern const std::wstring Line;  // between two groups of a bar
// So many of them in each group, and something else after the last one.
[[nodiscard]] std::wstring tools(std::span<const ToolPart> parts, std::span<const std::size_t> groups, View after);

// ---- Settings ----

[[nodiscard]] std::wstring label(const SettingPart& part, View more = {});
[[nodiscard]] std::wstring control(const SettingPart& part, View more = {});
// Of the panel. `name` is what the row is found by: ScaleRow, with ScaleHolder in it.
[[nodiscard]] std::wstring row(View name, View words, View inside);
[[nodiscard]] std::wstring row(const SettingPart& part, View beside = {});
// A part of the panel that can be closed: TimeHeader, TimeArrow, TimeWords and TimeRows.
[[nodiscard]] std::wstring group(const wchar_t* title, View rows, View atTheRight = {});
[[nodiscard]] std::wstring quiet(View name, View more = {});

// ---- The row for the tool, above the picture ----

[[nodiscard]] std::wstring some(View name, View inside);  // what stands together
[[nodiscard]] std::wstring labeled(const SettingPart& part);
[[nodiscard]] std::wstring boxAndSlider(const SettingPart& part);
// Each for a ColorBox. The first has a box to type in, the second the most usual colors in a row, and the third is like a list.
[[nodiscard]] std::wstring colorBox(View name);
[[nodiscard]] std::wstring colorRow(View name);
[[nodiscard]] std::wstring colorList(View name, int width);
[[nodiscard]] std::wstring zoomOptions();
[[nodiscard]] std::wstring optionsRow(View groups, View atTheRight = {});

// ---- The rest ----

[[nodiscard]] std::wstring saveButton(const Icon& icon);
[[nodiscard]] std::wstring commandRow(View left, View right);
[[nodiscard]] std::wstring picture(View under, View over, View around);
[[nodiscard]] std::wstring middleRow(View tools, View picture, View panel);
[[nodiscard]] std::wstring plain(View name, View more = {});
[[nodiscard]] std::wstring statusRow(int row, View finished, View atTheRight);
[[nodiscard]] std::wstring zoomPercent();
// Rows above the place where a problem shows, and below it. The one below it is the middle.
[[nodiscard]] std::wstring window(View moreStyles, int rows, View above, View below);

}  // namespace markup
}  // namespace snip::editing
