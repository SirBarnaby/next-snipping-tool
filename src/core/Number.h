#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace snip {

// Nothing but digits, and not more of them than always fit.
[[nodiscard]] inline std::optional<std::uint64_t> readNumber(std::wstring_view digits) noexcept {
    constexpr std::size_t Most = 19;
    if (digits.empty() || digits.size() > Most ||
        !std::ranges::all_of(digits, [](wchar_t letter) { return letter >= L'0' && letter <= L'9'; })) {
        return std::nullopt;
    }
    std::uint64_t number = 0;
    for (const wchar_t digit : digits) {
        number = number * 10 + static_cast<std::uint64_t>(digit - L'0');
    }
    return number;
}

}  // namespace snip
