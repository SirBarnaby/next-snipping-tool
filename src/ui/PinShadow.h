#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "core/Shadow.h"
#include "win/Handle.h"

#include <windows.h>

#include <memory>

namespace snip::ui {

// A faint shadow under a pin, as Windows 10 gives its own windows. It is a window by itself, right below the pin,
// because clicks have to go through it to whatever lies there. The pin says when anything about it has changed. Only
// that the pin is on another desktop it finds out by itself.
class PinShadow {
public:
    // `isUnseen` for tests: never reaches the screen.
    PinShadow(HWND pin, bool isUnseen);
    ~PinShadow();
    PinShadow(const PinShadow&) = delete;
    PinShadow& operator=(const PinShadow&) = delete;

    // For a pin of this size, or of this shape if it can be seen through. Costs little if that is as before.
    void draw(int width, int height, const std::shared_ptr<const Image>& shape, int opacity);
    void fade(int opacity) const;
    // The pin was moved, shown, hidden or brought to the front, or the desktop is another one.
    void follow() const;

    [[nodiscard]] HWND window() const noexcept { return window_.get(); }
    [[nodiscard]] int margin() const noexcept { return style_.margin(); }  // around the pin, on each side
    [[nodiscard]] Image picture() const { return shape_ ? ofShape_ : shadowOf(drawn_.width(), drawn_.height(), style_); }

    // What it looks like at this scaling.
    [[nodiscard]] static ShadowStyle styleFor(unsigned dpi) noexcept;

private:
    static void CALLBACK onCloak(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);

    HWND pin_;
    Owned<HWND, DestroyWindow> window_;
    ShadowStyle style_;
    Rect drawn_;  // the size of the pin when it was drawn last
    std::shared_ptr<const Image> shape_;  // likewise
    Image ofShape_;  // what that came to. It takes too long to make it once more while the pin is closed
    Owned<HWINEVENTHOOK, UnhookWinEvent> hook_;
};

}  // namespace snip::ui
