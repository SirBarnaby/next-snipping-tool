#pragma once

#include "controls/Xaml.h"

#include <optional>
#include <string>

namespace snip::controls {

// The title of a window whose content reaches up to its top edge, as in Windows' own apps: the words, and the three
// buttons that every window has. The rest of its frame stays Windows'.
//
// What shows lies over the content and has no ground of its own. The mouse belongs to a clear window in front of it.
// It says what is where, and Windows then moves the window, snaps it and makes it larger by itself.
class TitleStrip {
public:
    static constexpr int Height = 32;       // at 100% scaling
    static constexpr int ButtonWidth = 46;  // each

    // For a window that stays as long as this.
    explicit TitleStrip(HWND window);
    ~TitleStrip();
    TitleStrip(const TitleStrip&) = delete;
    TitleStrip& operator=(const TitleStrip&) = delete;

    // To lie over everything else, at the top.
    [[nodiscard]] const xaml::Controls::Grid& content() const noexcept { return content_; }

    // Whether the window has it now, or the title that Windows makes.
    void show(bool isShown);
    [[nodiscard]] bool isShown() const noexcept { return isShown_; }
    void setTitle(const std::wstring& title) const;

    // What the window hears goes through here first. Nothing if it is for the window itself.
    [[nodiscard]] std::optional<LRESULT> handle(UINT message, WPARAM wide, LPARAM data);
    // The content begins below this many pixels, since Windows draws the edge of the window there.
    [[nodiscard]] int edge() const noexcept;
    // The window has another size now.
    void fit();

private:
    static LRESULT CALLBACK onMouse(HWND cover, UINT message, WPARAM wide, LPARAM data) noexcept;
    [[nodiscard]] LRESULT hear(UINT message, WPARAM wide, LPARAM data);
    [[nodiscard]] std::optional<LRESULT> fitClient(WPARAM wide, LPARAM data) const;
    [[nodiscard]] LRESULT spotAt(POINT onDesktop) const;
    [[nodiscard]] int frame() const;  // that Windows would draw above the content, without the title
    void extendFrame() const;
    void paintEdge() const;
    void openMenu(POINT onDesktop) const;
    // Of the three buttons, such as HTCLOSE. HTNOWHERE for none.
    void point(LRESULT button, bool isDown);

    HWND window_ = nullptr;
    HWND cover_ = nullptr;
    xaml::Controls::Grid content_{nullptr};
    bool isShown_ = false;
    LRESULT pointed_ = HTNOWHERE;
    LRESULT pressed_ = HTNOWHERE;
};

}  // namespace snip::controls
