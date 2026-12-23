#pragma once

#include <windows.h>

#include <functional>
#include <memory>

namespace snip::recorder {

// Whether someone has to sign in before they can see the desktop.
[[nodiscard]] bool isPcLocked() noexcept;

// A window that nobody ever sees. Through it the thread that made it hears that the PC locks,
// goes to sleep or changes its screens, and other threads can call that thread. It needs a
// message loop.
class NoticeWindow {
public:
    enum class Notice {
        Called,
        Locked,
        Sleeping,
        ScreensChanged,
    };

    // `hear` must not throw. It may destroy the window.
    explicit NoticeWindow(std::function<void(Notice)> hear);
    ~NoticeWindow();
    NoticeWindow(const NoticeWindow&) = delete;
    NoticeWindow& operator=(const NoticeWindow&) = delete;

    // From any thread. Doesn't wait.
    void call() const noexcept;

private:
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM what, LPARAM more) noexcept;

    std::shared_ptr<const std::function<void(Notice)>> hear_;
    HWND window_ = nullptr;
    HPOWERNOTIFY sleep_ = nullptr;
};

}  // namespace snip::recorder
