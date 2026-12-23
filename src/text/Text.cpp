#include "text/Text.h"

#include <array>
#include <cstddef>
#include <stdexcept>

namespace snip {

namespace {

constexpr std::array Words{
#define SNIP_TEXT(name, words) std::wstring_view(words),
#include "text/English.inc"
#undef SNIP_TEXT
};

}  // namespace

std::wstring_view text(Text name) noexcept {
    return Words[static_cast<std::size_t>(name)];
}

std::wstring text(Text name, std::initializer_list<std::wstring_view> values) {
    const std::wstring_view words = text(name);
    std::wstring result;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] != L'{') {
            result += words[i];
            continue;
        }
        // Always one digit and a closing brace, which TextTests checks.
        const auto value = static_cast<std::size_t>(words[i + 1] - L'0');
        if (value >= values.size()) {
            throw std::invalid_argument("a value for the text is missing");
        }
        result += values.begin()[value];
        i += 2;
    }
    return result;
}

std::wstring countedText(std::size_t count, Text one, Text other, std::wstring_view value) {
    return count == 1 ? text(one, {value}) : text(other, {std::to_wstring(count), value});
}

}  // namespace snip
