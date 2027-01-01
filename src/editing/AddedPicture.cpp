#include "editing/AddedPicture.h"

#include "editing/Framing.h"
#include "recorder/Resizer.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace snip::editing {
namespace {

constexpr double Longest = 16'384;  // that the graphics card can hold
constexpr double Most = 0.75;  // of each side, for one that is larger than what it lies on. So its corners can be taken

Extent scaled(const Image& picture, double by) noexcept {
    const auto pixels = [by](std::uint32_t length) { return std::max(1U, static_cast<std::uint32_t>(std::lround(length * by))); };
    return {.width = pixels(picture.width()), .height = pixels(picture.height())};
}

}  // namespace

marks::Mark addedPicture(Image picture, const Rect& on) {
    const double across = static_cast<double>(on.width()) / picture.width();
    const double down = static_cast<double>(on.height()) / picture.height();
    const double room = std::min(across, down);
    const Extent shown = scaled(picture, room < 1 ? room * Most : 1);
    const double fits = Longest / std::max(picture.width(), picture.height());
    Image kept = multipliedByAlpha(std::move(picture));
    // A photo can have many times the pixels of what it lies on. As many are kept as it takes to cover all of that, if
    // it isn't much longer one way than the other.
    if (const double enough = std::min({std::max(across, down), 2 * room, fits}); enough < 1) {
        const Extent size = scaled(kept, enough);
        recorder::Resizer resizer({.width = kept.width(), .height = kept.height()}, size);
        resizer.keepAlpha();
        Image fewer(size.width, size.height);
        (void)resizer.resize(kept, fewer, 0, kept.height());
        kept = std::move(fewer);
    }
    const int left = on.left + (on.width() - static_cast<int>(shown.width)) / 2;
    const int top = on.top + (on.height() - static_cast<int>(shown.height)) / 2;
    return {.id = 0,
            .style = {},
            .what = marks::Photo{.picture = std::make_shared<const Image>(std::move(kept)),
                                 .place = {left, top, left + static_cast<int>(shown.width), top + static_cast<int>(shown.height)}}};
}

}  // namespace snip::editing
