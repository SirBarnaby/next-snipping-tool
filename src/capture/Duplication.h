#pragma once

#include "capture/Pointer.h"
#include "capture/Screen.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "win/Clock.h"

#include <optional>
#include <utility>
#include <vector>

namespace snip::capture {

// Windows' own copy of a screen (Desktop Duplication). A process can have one for each screen,
// so only ScreenCapture makes them.
class Duplication {
public:
    // What Windows lends. It must go before the next one is asked for.
    class Loan {
    public:
        Loan(Loan&& other) noexcept
            : from_(std::exchange(other.from_, nullptr)), picture_(std::move(other.picture_)),
              appeared_(other.appeared_), changed_(std::move(other.changed_)), pointerChanged_(other.pointerChanged_) {}
        Loan& operator=(Loan&&) = delete;
        ~Loan() {
            picture_.Reset();
            if (from_) {
                from_->ReleaseFrame();
            }
        }

        // Null if the picture is the same as before, which includes the empty one that nearly
        // every new duplication starts with.
        [[nodiscard]] ID3D11Texture2D* picture() const noexcept { return picture_.Get(); }
        [[nodiscard]] Time appeared() const noexcept { return appeared_; }
        [[nodiscard]] const std::vector<Rect>& changed() const noexcept { return changed_; }
        [[nodiscard]] bool pointerChanged() const noexcept { return pointerChanged_; }

    private:
        friend class Duplication;
        explicit Loan(IDXGIOutputDuplication* from) noexcept : from_(from) {}

        IDXGIOutputDuplication* from_;
        ComPtr<ID3D11Texture2D> picture_;
        Time appeared_{};
        std::vector<Rect> changed_;
        bool pointerChanged_ = false;
    };
    // Throws std::system_error if Windows refuses, as it does while the PC is locked.
    Duplication(const graphics::Device& device, const Screen& screen);

    // What is new since the last call, if anything. Throws if Windows has taken the screen away.
    // It never waits, because waiting in there can hold up everyone who draws with the device.
    [[nodiscard]] std::optional<Loan> next();

    [[nodiscard]] const Pointer& pointer() const noexcept { return pointer_; }

private:
    [[nodiscard]] std::vector<Rect> readChanges(const DXGI_OUTDUPL_FRAME_INFO& info);
    [[nodiscard]] bool readPointer(const DXGI_OUTDUPL_FRAME_INFO& info);

    ComPtr<IDXGIOutputDuplication> duplication_;
    Pointer pointer_;
    std::vector<std::byte> details_;
};

}  // namespace snip::capture
