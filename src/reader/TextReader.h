#pragma once

#include "core/Image.h"

#include <span>
#include <string>
#include <string_view>

// Windows' own text reader, which works without the internet.
namespace snip::reader {

// Whether Windows has it for one of the person's languages. Quick, but for the first time.
[[nodiscard]] bool canRead() noexcept;

// The words on a picture, a line for each line. Empty if there are none, or if it can't be read. This
// can take a second, so not on a thread that somebody waits for. COM must be initialized on it, for
// many threads.
[[nodiscard]] std::wstring textIn(const Image& picture);

// How the words of a line belong together. Chinese and Japanese put nothing between them.
[[nodiscard]] std::wstring lineOf(std::span<const std::wstring_view> words);

}  // namespace snip::reader
