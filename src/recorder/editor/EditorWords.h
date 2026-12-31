#pragma once

#include "recorder/Clip.h"
#include "recorder/Color.h"
#include "recorder/Hundredths.h"
#include "recorder/editor/EditorLife.h"
#include "recorder/editor/EditorTools.h"
#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// What the editor's window says, where words and numbers come together.
namespace snip::recorder::editor {

// Such as 0.05, always with two places.
[[nodiscard]] std::wstring secondsWords(Hundredths time, wchar_t decimalPoint);
// What somebody has typed, with a point or a comma. Nothing if it is no time.
[[nodiscard]] std::optional<Hundredths> readSeconds(std::wstring_view words) noexcept;

// A frame, counted from 0. The first one is shown, the second is for Narrator.
[[nodiscard]] std::wstring framePosition(std::size_t frame, std::size_t count);
[[nodiscard]] std::wstring frameName(std::size_t frame, std::size_t count, Hundredths delay, wchar_t decimalPoint);

// The frames that are chosen, and what they take in the GIF if that is known.
[[nodiscard]] std::wstring chosenWords(std::size_t count, std::optional<std::uint64_t> bytes, wchar_t decimalPoint);

struct GifWords {
    std::wstring pixels;
    std::wstring rate;
    std::wstring frames;
    std::wstring length;
    std::wstring colors;
    std::wstring size;
    std::wstring name;  // all of it, for Narrator
};
[[nodiscard]] GifWords gifWords(const Clip& clip, std::uint64_t bytes, wchar_t decimalPoint);
// How large it was as it was recorded, if that is something else.
// For Narrator: what it is, what it says and where it lies. `kind` is the name of its tool.
[[nodiscard]] std::wstring markName(const marks::Mark& mark, const std::wstring& kind);
[[nodiscard]] std::wstring recordedSizeWords(std::uint64_t bytes, std::uint64_t recorded, wchar_t decimalPoint);

// ---- Settings ----

struct SettingWords {
    Text label;  // beside it. What it belongs to stands above
    Text name;   // for Narrator and the tooltip, which have to do without that
};
[[nodiscard]] SettingWords wordsOf(Setting setting) noexcept;
// What stands in its box.
[[nodiscard]] std::wstring valueWords(Setting setting, std::int32_t value, wchar_t decimalPoint);
// What somebody has typed there, with or without its unit. Nothing if it is no number.
[[nodiscard]] std::optional<std::int32_t> readValue(Setting setting, std::wstring_view words) noexcept;
// What its list offers. Nothing if it has none.
[[nodiscard]] std::span<const std::int32_t> usualValues(Setting setting) noexcept;
// How far the arrow keys go from a value, up or down.
[[nodiscard]] std::int32_t stepFrom(Setting setting, std::int32_t value, bool isUp) noexcept;

// Such as #0078D7, and the way back.
[[nodiscard]] std::wstring colorWords(Rgb color);
[[nodiscard]] std::optional<Rgb> readColor(std::wstring_view words) noexcept;

struct ProblemWords {
    std::wstring what;
    std::wstring why;  // or what to do
};
// `place` is where the GIF is, or empty.
[[nodiscard]] ProblemWords problemWords(const EditorLife::Problem& problem, const std::wstring& place);
[[nodiscard]] ProblemWords problemWords(Text what, std::optional<SaveFailure> why, const std::wstring& place = {});

// The name of the file, or that a GIF is being edited.
[[nodiscard]] std::wstring titleWords(const std::wstring& place);

}  // namespace snip::recorder::editor
