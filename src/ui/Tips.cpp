#include "ui/Tips.h"

#include "win/OutOfPictures.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <utility>

namespace snip::ui {

Tips::Tips(HWND owner) : owner_(owner) {
    INITCOMMONCONTROLSEX controls{.dwSize = sizeof controls, .dwICC = ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    window_.reset(CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, TOOLTIPS_CLASSW, nullptr,
                                  WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr),
                                  nullptr));
    if (window_) {
        SetLayeredWindowAttributes(window_.get(), 0, 255, LWA_ALPHA);
        keepOutOfPictures(window_.get());
    }
}

void Tips::setDark(bool isDark) const {
    // Not documented, but the taskbar's own tooltips do it. Where it isn't known they stay light.
    SetWindowTheme(window_.get(), isDark ? L"DarkMode_Explorer" : nullptr, nullptr);
}

void Tips::hide() const {
    SendMessageW(window_.get(), TTM_POP, 0, 0);
}

void Tips::set(std::vector<Tip> tips) {
    if (!window_ || tips == tips_) {
        return;
    }
    TOOLINFOW tool{};
    tool.cbSize = TTTOOLINFOW_V2_SIZE;  // the older common controls refuse a larger one, without a word
    tool.uFlags = TTF_SUBCLASS;
    tool.hwnd = owner_;
    for (std::size_t i = 0; i < tips_.size(); ++i) {
        tool.uId = i;
        SendMessageW(window_.get(), TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
    tips_ = std::move(tips);
    for (std::size_t i = 0; i < tips_.size(); ++i) {
        const Rect& place = tips_[i].place;
        tool.uId = i;
        tool.rect = {place.left, place.top, place.right, place.bottom};
        tool.lpszText = tips_[i].words.data();
        SendMessageW(window_.get(), TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
}

}  // namespace snip::ui
