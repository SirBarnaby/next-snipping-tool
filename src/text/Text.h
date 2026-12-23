#pragma once

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>

namespace snip {

// Names for everything the app shows. The words are in English.inc.
enum class Text {
#define SNIP_TEXT(name, words) name,
#include "text/English.inc"
#undef SNIP_TEXT
};

[[nodiscard]] std::wstring_view text(Text name) noexcept;

// Puts values in for {0}, {1} and so on.
[[nodiscard]] std::wstring text(Text name, std::initializer_list<std::wstring_view> values);

// One row for 1 and another for every other number. `value` is {0} in the first. In the other the
// number is {0} and `value` is {1}.
[[nodiscard]] std::wstring countedText(std::size_t count, Text one, Text other, std::wstring_view value = {});

}  // namespace snip
