#include "recorder/gif/OneFrame.h"

#include "recorder/gif/FramePainter.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace snip::recorder::gif {
namespace {

void paint(FramePainter painter, const Area& area) {
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        painter.paintRow(y);
    }
}

void copyInto(Image& image, const Picture& shown) {
    for (std::uint32_t y = 0; y < image.height(); ++y) {
        std::byte* pixel = image.row(y).data();
        for (const Rgb color : shown.row(y)) {
            storeColor(pixel, color);
            pixel += Image::BytesPerPixel;
        }
    }
}

}  // namespace

void ColorReducer::reduce(Image& image, const Area& changed) {
    const bool isFirst = !pictures_ || pictures_->wanted.width() != image.width() || pictures_->wanted.height() != image.height();
    if (isFirst) {
        const Picture nothing(image.width(), image.height());
        pictures_.emplace(nothing, nothing, nothing);
        missed_ = {};
    }
    if (!palette_->fixed) {
        reduceAlone(image);
        return;
    }
    if (!nearest_) {
        nearest_.emplace(palette_->fixed->colors());
    }
    const Area area = isFirst ? Area{.right = image.width(), .bottom = image.height()} : changed;
    if (!area.empty()) {
        pictures_->wanted.copy(image, around(missed_, area));
        paint(FramePainter({pictures_->before, pictures_->wanted, pictures_->shown}, area, *palette_->fixed, &*nearest_, palette_->closeness), area);
        std::swap(pictures_->before, pictures_->wanted);
        missed_ = area;
    }
    copyInto(image, pictures_->shown);
}

void ColorReducer::reduceAlone(Image& image) {
    const Area whole{.right = image.width(), .bottom = image.height()};
    auto& [nothing, wanted, shown] = *pictures_;
    wanted.copy(image, whole);
    ColorCounter colors;
    countNewColors(nothing, wanted, whole, colors);
    if (colors.entries().size() <= palette_->most) {
        return;
    }
    const ColorTable table = ColorTable::forColors(colors, palette_->most);
    NearestColors nearest(table.colors());
    shown = nothing;
    paint(FramePainter({nothing, wanted, shown}, whole, table, &nearest, palette_->closeness), whole);
    copyInto(image, shown);
}

}  // namespace snip::recorder::gif
