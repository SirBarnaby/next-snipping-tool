#pragma once

#include "core/Rect.h"

#include <span>

namespace snip {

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

private:
    [[nodiscard]] bool fits(int level) const noexcept;

    // Not in whole pixels, or it would creep away with every step.
    double left_;
    double top_;
    int width_;  // at real size
    int height_;
    int level_ = 0;
    int opacity_ = 100;
};

}  // namespace snip
