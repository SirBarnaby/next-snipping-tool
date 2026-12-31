#include "app/SmallPictures.h"

#include "core/RecentSnips.h"
#include "recorder/Resizer.h"
#include "theme/Look.h"
#include "ui/PreviewLayout.h"
#include "win/Com.h"

#include <algorithm>
#include <utility>

namespace snip::app {

Image smallPicture(const Image& picture) {
    // Sharp up to 200%, and still good enough above that.
    const Rect place = ui::fit({static_cast<int>(picture.width()), static_cast<int>(picture.height())},
                               {0, 0, 2 * look::menu::PictureWidth, 2 * look::menu::PictureHeight});
    Image reduced(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()));
    if (reduced.width() == picture.width() && reduced.height() == picture.height()) {
        return picture;
    }
    recorder::Resizer({picture.width(), picture.height()}, {reduced.width(), reduced.height()}).resize(picture, reduced, 0, picture.height());
    return reduced;
}

void SmallPictures::make(SnipNumber snip, Read read) {
    {
        const std::scoped_lock lock(mutex_);
        ++all_[snip].onTheirWay;
        // A long series has no use for all of them. If an old one is wanted after all, it is made again.
        for (auto each = all_.begin(); all_.size() > RecentRemembered && each != all_.end();) {
            each = each->second.onTheirWay == 0 ? all_.erase(each) : std::next(each);
        }
    }
    worker_.add([this, snip, read = std::move(read)] {
        std::shared_ptr<const Image> reduced;
        try {
            const ComHere com;
            if (const auto picture = read(); picture && !picture->empty()) {
                reduced = std::make_shared<const Image>(smallPicture(*picture));
            }
        } catch (const std::exception&) {
            reduced.reset();  // too little memory. The menu does without
        }
        const std::scoped_lock lock(mutex_);
        Small& mine = all_[snip];
        --mine.onTheirWay;
        mine.picture = std::move(reduced);
        changed_.notify_all();
    });
}

bool SmallPictures::has(SnipNumber snip) const {
    const std::scoped_lock lock(mutex_);
    return all_.contains(snip);
}

void SmallPictures::wait(std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, longest, [this] { return std::ranges::all_of(all_, [](const auto& each) { return each.second.onTheirWay == 0; }); });
}

std::shared_ptr<const Image> SmallPictures::find(SnipNumber snip) const {
    const std::scoped_lock lock(mutex_);
    const auto found = all_.find(snip);
    return found == all_.end() ? nullptr : found->second.picture;
}

}  // namespace snip::app
