#include "app/SmallPictures.h"

#include "core/RecentSnips.h"
#include "recorder/Resizer.h"
#include "ui/PreviewLayout.h"
#include "win/Com.h"

#include <algorithm>
#include <utility>

namespace snip::app {

namespace {

// The resizer knows only colors. So what can be seen through goes through it twice, as colors with their alpha
// multiplied in and as a picture of the alpha alone.
template <typename Resize>
Image resizedWithAlpha(const Image& picture, Resize resize) {
    Image alpha = picture;
    const auto parts = alpha.pixels();
    for (std::size_t i = 0; i < parts.size(); i += Image::BytesPerPixel) {
        std::ranges::fill(parts.subspan(i, Image::BytesPerPixel - 1), parts[i + 3]);
    }
    const Image reducedAlpha = resize(alpha);
    Image reduced = resize(multipliedByAlpha(picture));
    const auto pixels = reduced.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        const auto share = std::to_integer<unsigned>(reducedAlpha.pixels()[i]);
        for (std::size_t color = i; color < i + 3; ++color) {
            pixels[color] = share == 0 ? std::byte{0} : static_cast<std::byte>(std::min((std::to_integer<unsigned>(pixels[color]) * 255 + share / 2) / share, 255U));
        }
        pixels[i + 3] = static_cast<std::byte>(share);
    }
    return reduced;
}

}  // namespace

// In a menu it is sharp up to 200%, and still good enough above that.
Image smallPicture(const Image& picture, ui::Size most) {
    const Rect place = ui::fit({static_cast<int>(picture.width()), static_cast<int>(picture.height())}, {0, 0, most.width, most.height});
    const auto width = static_cast<std::uint32_t>(place.width());
    const auto height = static_cast<std::uint32_t>(place.height());
    if (width == picture.width() && height == picture.height()) {
        return picture;
    }
    recorder::Resizer resizer({picture.width(), picture.height()}, {width, height});
    const auto resize = [&](const Image& from) {
        Image reduced(width, height);
        resizer.resize(from, reduced, 0, from.height());
        return reduced;
    };
    return picture.isOpaque() ? resize(picture) : resizedWithAlpha(picture, resize);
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
