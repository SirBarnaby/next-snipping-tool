#include "app/Inbox.h"

#include "win/Handle.h"

#include <utility>

namespace snip::app {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingInbox";
constexpr UINT WorkCame = WM_APP;

}  // namespace

Inbox::Inbox() {
    WNDCLASSW description{};
    description.lpfnWndProc = onMessage;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    window_ = CreateWindowExW(0, WindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for messages");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

Inbox::~Inbox() {
    DestroyWindow(window_);
}

void Inbox::add(std::function<void()> work) {
    bool wasEmpty = false;
    {
        const std::scoped_lock lock(mutex_);
        wasEmpty = waiting_.empty();
        waiting_.push_back(std::move(work));
    }
    // One message is enough for all that comes until it is handled.
    if (wasEmpty) {
        PostMessageW(window_, WorkCame, 0, 0);
    }
}

void Inbox::empty() {
    std::vector<std::function<void()>> work;
    {
        const std::scoped_lock lock(mutex_);
        work.swap(waiting_);
    }
    for (std::size_t i = 0; i < work.size(); ++i) {
        try {
            work[i]();
        } catch (...) {
            // One piece that fails must not take the others with it.
        }
    }
}

LRESULT CALLBACK Inbox::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<Inbox*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message != WorkCame || !self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        self->empty();
    } catch (...) {
        // Only getting memory can fail here, and nothing may leave a window procedure.
    }
    return 0;
}

}  // namespace snip::app
