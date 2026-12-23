#include "app/Inbox.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip::app {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingInbox";
constexpr UINT WorkCame = WM_APP;

}  // namespace

Inbox::Inbox() : window_(makeHiddenWindow(WindowClass, windowProcOf<Inbox, &Inbox::handle>, this, Hears::Messages)) {}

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

LRESULT Inbox::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message != WorkCame) {
        return DefWindowProcW(window_, message, wide, data);
    }
    empty();
    return 0;
}

}  // namespace snip::app
