#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "core/Shadow.h"
#include "win/Handle.h"

#include <windows.h>

#include <memory>

namespace snip::ui {

// A faint shadow under a pin, as Windows 10 gives its own windows. It is a window by itself, right below the pin,
// because clicks have to go through it to whatever lies there. The pin says when anything about it has changed.
class PinShadow {
public:
    // On the same desktops as the pin. `isUnseen` for tests: never reaches the screen.
    PinShadow(HWND pin, bool isUnseen);

    // For a pin of this size, or of this shape if it can be seen through. Costs little if that is as before.
    void draw(int width, int height, const std::shared_ptr<const Image>& shape, int opacity);
    void fade(int opacity) const;
    // The pin was moved, shown, hidden or brought to the front.
    void follow() const;

    [[nodiscard]] HWND window() const noexcept { return window_.get(); }
    [[nodiscard]] int margin() const noexcept { return style_.margin(); }  // around the pin, on each side
    [[nodiscard]] Image picture() const { return shadowOf(drawn_.width(), drawn_.height(), style_, shape_.get()); }

private:
    HWND pin_;
    Owned<HWND, DestroyWindow> window_;
    ShadowStyle style_;
    Rect drawn_;  // the size of the pin when it was drawn last
    std::shared_ptr<const Image> shape_;  // likewise
};

}  // namespace snip::ui
