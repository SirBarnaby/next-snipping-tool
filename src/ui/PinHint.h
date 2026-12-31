#pragma once

#include "core/Image.h"
#include "theme/Motion.h"
#include "ui/Canvas.h"
#include "ui/TipLayout.h"
#include "ui/WindowAutomation.h"
#include "win/Alarm.h"
#include "win/Handle.h"
#include "win/Redraws.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <memory>

namespace snip::ui {

// Says below the first pin what the mouse does with it. It is in no snip, clicks go through it, and it goes by itself
// after a while. Whoever has it takes it away as soon as somebody uses the pin.
class PinHint {
public:
    // `isUnseen` for tests: never reaches the screen.
    PinHint(HWND pin, Fonts& fonts, const WindowsLook& look, bool isUnseen);
    ~PinHint();
    PinHint(const PinHint&) = delete;
    PinHint& operator=(const PinHint&) = delete;

    void go();

    [[nodiscard]] HWND window() const noexcept { return window_.get(); }
    [[nodiscard]] const PinHintLayout& layout() const noexcept { return layout_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void fade(const motion::Path& opacity);
    void redrawn();  // one step of that

    PinHintLayout layout_;
    Image picture_;
    bool moves_;
    motion::Moving opacity_;
    bool isGoing_ = false;
    Owned<HWND, DestroyWindow> window_;
    std::unique_ptr<WindowAutomation> automation_;
    Redraws eachRedraw_;
    Alarm timeUp_;
};

}  // namespace snip::ui
