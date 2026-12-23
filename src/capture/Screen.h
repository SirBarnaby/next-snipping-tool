#pragma once

#include "core/Rect.h"
#include "win/Clock.h"
#include "win/Com.h"

#include <dxgi1_6.h>

#include <string>
#include <vector>

namespace snip::capture {

struct Screen {
    std::wstring name;  // Windows' own, such as \\.\DISPLAY1
    Rect area;          // on the desktop that spans all screens
    Time redraw{};      // how long it shows one picture
    bool turned = false;
    ComPtr<IDXGIAdapter1> adapter;  // the graphics chip that drives it
    ComPtr<IDXGIOutput1> output;
};

[[nodiscard]] constexpr Rect toRect(const RECT& rect) noexcept {
    return {rect.left, rect.top, rect.right, rect.bottom};
}

// The screens in use now. Look again after WM_DISPLAYCHANGE.
[[nodiscard]] std::vector<Screen> findScreens();

}  // namespace snip::capture
