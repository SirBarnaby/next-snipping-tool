#include "recorder/gif/OneFrame.h"

#include "recorder/gif/FramePainter.h"
#include "recorder/gif/NearestColors.h"
#include "recorder/gif/Picture.h"

#include <cstddef>
#include <cstdint>

namespace snip::recorder::gif {

void reduceColorsOf(Image& image, const Palette& palette) {
    const Area whole{.right = image.width(), .bottom = image.height()};
    const Picture nothing(image.width(), image.height());
    Picture wanted = nothing;
    wanted.copy(image, whole);
    ColorCounter colors;
    if (!palette.fixed) {
        countNewColors(nothing, wanted, whole, colors);
        if (colors.entries().size() <= palette.most) {
            return;
        }
    }
    const ColorTable table = palette.fixed ? *palette.fixed : ColorTable::forColors(colors, palette.most);
    NearestColors nearest(table.colors());
    Picture shown = nothing;
    FramePainter painter({nothing, wanted, shown}, whole, table, &nearest, palette.closeness);
    for (std::uint32_t y = 0; y < image.height(); ++y) {
        painter.paintRow(y);
        std::byte* pixel = image.row(y).data();
        for (const Rgb color : shown.row(y)) {
            storeColor(pixel, color);
            pixel += Image::BytesPerPixel;
        }
    }
}

}  // namespace snip::recorder::gif
