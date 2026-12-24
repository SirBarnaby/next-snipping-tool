#pragma once

#include "capture/Pointer.h"
#include "capture/Screen.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "win/Clock.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace snip::capture {

// Windows' own copy of a screen (Desktop Duplication). A process can have one for each screen,
// so only ScreenCapture makes them.
class Duplication {
public:
    struct GiveBack {
        void operator()(IDXGIOutputDuplication* from) const noexcept { from->ReleaseFrame(); }
    };
    // What Windows lends. It must go before the next one is asked for.
    struct Loan {
        std::unique_ptr<IDXGIOutputDuplication, GiveBack> from;  // first, so it goes last
        // Null if the picture is the same as before, which includes the empty one that nearly
        // every new duplication starts with. Of a turned screen it is as if that weren't turned.
        ComPtr<ID3D11Texture2D> picture;
        Time appeared{};
        std::vector<Rect> changed;  // as people see the screen, also if it is turned
        bool pointerChanged = false;
    };

    // Throws std::system_error if Windows refuses, as it does while the PC is locked.
    Duplication(const graphics::Device& device, const Screen& screen);

    // What is new since the last call, if anything. Throws if Windows has taken the screen away.
    // It never waits, because waiting in there can hold up everyone who draws with the device.
    [[nodiscard]] std::optional<Loan> next();

    // Its place is as people see the screen, also if that is turned.
    [[nodiscard]] const Pointer& pointer() const noexcept { return pointer_; }

private:
    [[nodiscard]] std::vector<Rect> readChanges(const DXGI_OUTDUPL_FRAME_INFO& info);
    [[nodiscard]] bool readPointer(const DXGI_OUTDUPL_FRAME_INFO& info);

    ComPtr<IDXGIOutputDuplication> duplication_;
    Turn turn_;
    std::int32_t width_;  // of the picture, before it is turned
    std::int32_t height_;
    Pointer pointer_;
    std::vector<std::byte> details_;
};

}  // namespace snip::capture
