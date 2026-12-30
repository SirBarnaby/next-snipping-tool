#pragma once

#include "core/Rect.h"
#include "win/Handle.h"

#include <windows.h>

#include <string>
#include <vector>

namespace snip::ui {

// Windows' own tooltips for a window that we draw ourselves. They also show while another program
// is the active one, and they stay out of snips and recordings.
class Tips {
public:
    struct Tip {
        Rect place;  // in the window
        std::wstring words;

        friend bool operator==(const Tip&, const Tip&) = default;
    };

    explicit Tips(HWND owner);
    // In place of all from before. Costs nothing if they are the same.
    void set(std::vector<Tip> tips);
    void setDark(bool isDark) const;
    void hide() const;  // the one that shows right now, if any
    [[nodiscard]] HWND window() const noexcept { return window_.get(); }

private:
    HWND owner_;
    Owned<HWND, DestroyWindow> window_;  // null if Windows can't make one, which is no reason to stop
    std::vector<Tip> tips_;
};

}  // namespace snip::ui
