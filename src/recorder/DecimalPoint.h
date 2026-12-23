#pragma once

#include <windows.h>

#include <array>

namespace snip::recorder {

// As the person has set it in Windows, for times and sizes.
[[nodiscard]] inline wchar_t decimalPoint() noexcept {
    std::array<wchar_t, 4> point{};
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, point.data(), static_cast<int>(point.size())) > 1
               ? point.front()
               : L'.';
}

}  // namespace snip::recorder
