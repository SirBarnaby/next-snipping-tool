#pragma once

#include "recorder/Area.h"
#include "recorder/Hundredths.h"
#include "recorder/editor/EditorLife.h"
#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <optional>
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

struct GifWords {
    std::wstring pixels;
    std::wstring length;
    std::wstring size;
    std::wstring name;  // all of it, for Narrator
};
[[nodiscard]] GifWords gifWords(Extent pixels, Hundredths length, std::uint64_t bytes, wchar_t decimalPoint);

// What the GIF would be at another speed, and how many frames go because it can't show them so quickly.
struct SpeedWords {
    std::wstring shown;
    std::wstring name;  // for Narrator
};
[[nodiscard]] SpeedWords speedWords(std::uint32_t percent, Hundredths length, std::size_t fewer, wchar_t decimalPoint);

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
