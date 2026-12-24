#include "app/HandOver.h"

#include <future>
#include <memory>
#include <utility>

namespace snip::app {

namespace {

// A place in memory with the number of the process that has handed over. It is there until that ends,
// however that happens.
std::wstring nameOf(const std::wstring& apart) { return L"Local\\SnippingHandsOver" + apart; }

using View = Owned<void*, UnmapViewOfFile>;

Handle leaveNumber(const std::wstring& apart) {
    Handle place(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DWORD), nameOf(apart).c_str()));
    if (const View view{place ? MapViewOfFile(place.get(), FILE_MAP_WRITE, 0, 0, sizeof(DWORD)) : nullptr}) {
        *static_cast<DWORD*>(view.get()) = GetCurrentProcessId();
    }
    return place;
}

// Null if there is none.
Handle processBefore(const std::wstring& apart) {
    const Handle place(OpenFileMappingW(FILE_MAP_READ, FALSE, nameOf(apart).c_str()));
    const View view{place ? MapViewOfFile(place.get(), FILE_MAP_READ, 0, 0, sizeof(DWORD)) : nullptr};
    const DWORD number = view ? *static_cast<const DWORD*>(view.get()) : 0;
    return Handle(number != 0 ? OpenProcess(SYNCHRONIZE, FALSE, number) : nullptr);
}

}  // namespace

HandOver::~HandOver() {
    if (thread_.joinable()) {
        thread_.join();
    }
}

void HandOver::begin() {
    if (!hasBegun_.exchange(true)) {
        thread_ = std::thread([this] { run(); });
    }
}

void HandOver::run() noexcept {
    const auto attempt = [](const auto& work) {
        try {
            work();
        } catch (...) {
            // Whatever it was, the rest is still to be done.
        }
    };
    attempt(doors_.takeAway);
    const auto hasLetGo = std::make_shared<std::promise<void>>();
    auto isFree = hasLetGo->get_future();
    attempt([&] {
        doors_.onAppsThread([this, attempt, hasLetGo] {
            attempt(doors_.letGo);
            hasLetGo->set_value();
        });
    });
    const Handle number = leaveNumber(apart_);
    if (isFree.wait_for(LongestForLettingGo) == std::future_status::ready) {
        attempt(doors_.startNext);
        attempt([this] { doors_.rescue(LongestForRescue); });
    } else {
        attempt([this] { doors_.rescue(LongestIfAllHangs); });
        attempt(doors_.startNext);  // it waits for our place for some seconds
    }
    attempt(doors_.end);
}

AfterHandOver::AfterHandOver(std::function<void()> hasEnded, const std::wstring& apart)
    : hasEnded_(std::move(hasEnded)), before_(processBefore(apart)) {
    if (before_) {
        RegisterWaitForSingleObject(
            &wait_, before_.get(), [](void* self, BOOLEAN) { static_cast<AfterHandOver*>(self)->hasEnded_(); }, this, INFINITE,
            WT_EXECUTEONLYONCE);
    }
}

AfterHandOver::~AfterHandOver() {
    if (wait_) {
        UnregisterWaitEx(wait_, INVALID_HANDLE_VALUE);  // waits until nothing is called any more
    }
}

}  // namespace snip::app
