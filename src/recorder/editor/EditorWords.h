#pragma once

#include "editing/Settings.h"
#include "recorder/Clip.h"
#include "recorder/Hundredths.h"
#include "recorder/editor/EditorLife.h"
#include "recorder/editor/EditorTools.h"
#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// What the editor's window says, where words and numbers come together.
namespace snip::recorder::editor {

using editing::colorWords;
using editing::readColor;
using editing::readSeconds;
using editing::readValue;
using editing::secondsWords;
using editing::SettingWords;
using editing::stepFrom;
using editing::usualValues;
using editing::valueWords;
using editing::wordsOf;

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
[[nodiscard]] std::wstring recordedSizeWords(std::uint64_t bytes, std::uint64_t recorded, wchar_t decimalPoint);

struct ProblemWords {
    std::wstring what;
    std::wstring why;  // or what to do. Empty if the first says it all
};
// `place` is where the GIF is, or empty.
[[nodiscard]] ProblemWords problemWords(const EditorLife::Problem& problem, const std::wstring& place);
[[nodiscard]] ProblemWords problemWords(Text what, std::optional<SaveFailure> why, const std::wstring& place = {});

// The name of the file, or that a GIF is being edited.
[[nodiscard]] std::wstring titleWords(const std::wstring& place);

}  // namespace snip::recorder::editor
