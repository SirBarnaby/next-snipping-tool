#pragma once

#include "core/Rect.h"

#include <cstdint>
#include <optional>
#include <span>

namespace snip {

// What is around a pin.
struct PinFrame {
    int border = 1;  // how wide the line around it is, or 0 for none
    bool isAccent = true;  // or gray
    bool hasShadow = true;

    friend bool operator==(const PinFrame&, const PinFrame&) = default;
};

// Where a pin is, how large and how faded. It starts exactly where it was snipped, at its real
// size, so that at first nothing seems to change.
class PinShape {
public:
    static constexpr int LeastOpacity = 20;  // percent. Fainter than this, nobody finds it again

    explicit PinShape(const Rect& snipped) noexcept;

    [[nodiscard]] Rect area() const noexcept;
    [[nodiscard]] int opacity() const noexcept { return opacity_; }
    [[nodiscard]] double zoom() const noexcept;
    [[nodiscard]] bool isRealSize() const noexcept { return level_ == 0; }

    void moveTo(Point corner) noexcept;
    void moveBy(int right, int down) noexcept;
    // Each step is a tenth larger or smaller. What is at `at` stays there, so zooming in and out
    // again ends where it began.
    void zoomBy(int steps, Point at) noexcept;
    void toRealSize(Point at) noexcept;
    void fadeBy(int steps) noexcept;  // up is more solid
    // Another picture of the same thing, such as after drawing or cropping. Its corner stays.
    void resize(int width, int height) noexcept;
    // Some of it always stays on a screen, or nobody could get hold of it again.
    void keepOn(std::span<const Rect> screens) noexcept;
    // A screen has gone, or it is smaller now. If less of the pin can be seen than before, it comes onto
    // the nearest one as a whole, or with its upper left corner if it is larger than that. It goes back
    // once it can be seen there again, unless somebody has moved it since.
    void follow(std::span<const Rect> before, std::span<const Rect> now) noexcept;

private:
    [[nodiscard]] bool fits(int level) const noexcept;
    void shift(int right, int down) noexcept;
    [[nodiscard]] std::int64_t shownOn(std::span<const Rect> screens) const noexcept;  // pixels
    void bringOnto(const Rect& screen) noexcept;

    // Not in whole pixels, or it would creep away with every step.
    double left_;
    double top_;
    int width_;  // at real size
    int height_;
    int level_ = 0;
    int opacity_ = 100;
    // Where it was before a screen went away.
    struct Before {
        double left;
        double top;
        std::int64_t shown;
    };
    std::optional<Before> before_;
};

}  // namespace snip
