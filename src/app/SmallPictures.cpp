#include "app/SmallPictures.h"

#include "core/RecentSnips.h"
#include "recorder/Resizer.h"
#include "theme/Look.h"

#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace snip::app {

Image smallPicture(const Image& picture) {
    // Sharp up to 200%, and still good enough above that.
    constexpr double Width = 2.0 * look::menu::PictureWidth;
    constexpr double Height = 2.0 * look::menu::PictureHeight;
    const double fits = std::min(Width / picture.width(), Height / picture.height());
    if (fits >= 1) {
        return picture;
    }
    const auto side = [fits](std::uint32_t length) { return std::max(1u, static_cast<std::uint32_t>(std::lround(length * fits))); };
    Image reduced(side(picture.width()), side(picture.height()));
    recorder::Resizer(picture.width(), picture.height(), reduced.width(), reduced.height()).resize(picture, reduced, 0, picture.height());
    return reduced;
}

void SmallPictures::make(SnipNumber snip, Read read) {
    {
        const std::scoped_lock lock(mutex_);
        ++all_[snip].onTheirWay;
        ++onTheirWay_;
        // A long series has no use for all of them. If an old one is wanted after all, it is made again.
        for (auto each = all_.begin(); all_.size() > RecentRemembered && each != all_.end();) {
            each = each->second.onTheirWay == 0 ? all_.erase(each) : std::next(each);
        }
    }
    worker_.add([this, snip, read = std::move(read)] {
        std::shared_ptr<const Image> reduced;
        try {
            const bool hasCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            if (const auto picture = read(); picture && !picture->empty()) {
                reduced = std::make_shared<const Image>(smallPicture(*picture));
            }
            if (hasCom) {
                CoUninitialize();
            }
        } catch (const std::exception&) {
            reduced.reset();  // too little memory. The menu does without
        }
        const std::scoped_lock lock(mutex_);
        Small& mine = all_[snip];
        --mine.onTheirWay;
        mine.picture = std::move(reduced);
        --onTheirWay_;
        changed_.notify_all();
    });
}

bool SmallPictures::has(SnipNumber snip) const {
    const std::scoped_lock lock(mutex_);
    return all_.contains(snip);
}

void SmallPictures::wait(std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, longest, [this] { return onTheirWay_ == 0; });
}

std::shared_ptr<const Image> SmallPictures::find(SnipNumber snip) const {
    const std::scoped_lock lock(mutex_);
    const auto found = all_.find(snip);
    return found == all_.end() ? nullptr : found->second.picture;
}

}  // namespace snip::app
