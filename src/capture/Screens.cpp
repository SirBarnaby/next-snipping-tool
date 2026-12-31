#include "capture/Screens.h"

#include <algorithm>
#include <utility>

namespace snip::capture {

namespace {

bool isSameChip(const Screen& a, const Screen& b) {
    DXGI_ADAPTER_DESC1 first{};
    DXGI_ADAPTER_DESC1 second{};
    return SUCCEEDED(a.adapter->GetDesc1(&first)) && SUCCEEDED(b.adapter->GetDesc1(&second)) &&
           first.AdapterLuid.LowPart == second.AdapterLuid.LowPart && first.AdapterLuid.HighPart == second.AdapterLuid.HighPart;
}

bool works(const graphics::Device& device) {
    return SUCCEEDED(device.device->GetDeviceRemovedReason());  // S_OK while nothing has reset it
}

}  // namespace

std::vector<Screens::One> Screens::look() {
    const std::scoped_lock lock(mutex_);
    std::vector<One> next;
    for (Screen& screen : findScreens()) {
        const auto same = std::ranges::find_if(all_, [&](const One& each) {
            return each.screen.name == screen.name && each.screen.area == screen.area && each.screen.turn == screen.turn &&
                   isSameChip(each.screen, screen) && works(each.device);
        });
        if (same != all_.end()) {
            One one = *same;
            one.screen.redraw = screen.redraw;  // all that can change without a new capture
            next.push_back(std::move(one));
            continue;
        }
        One one{.screen = screen, .device = {}, .capture = nullptr};
        // Screens on the same chip share the device, so pictures of either can be drawn on both.
        for (const std::vector<One>* const known : {&next, &all_}) {
            const auto beside = std::ranges::find_if(
                *known, [&](const One& each) { return isSameChip(each.screen, screen) && works(each.device); });
            if (beside != known->end()) {
                one.device = beside->device;
                break;
            }
        }
        if (!one.device.device) {
            one.device = graphics::createDevice(screen.adapter.Get());
        }
        one.capture = std::make_shared<ScreenCapture>(one.device, screen);
        next.push_back(std::move(one));
    }
    all_ = std::move(next);
    hasLooked_ = true;
    return all_;
}

std::vector<Screens::One> Screens::known() {
    {
        const std::scoped_lock lock(mutex_);
        if (hasLooked_) {
            return all_;
        }
    }
    return look();
}

}  // namespace snip::capture
