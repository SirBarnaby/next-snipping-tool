#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/gif/NearestColors.h"
#include "recorder/gif/Palette.h"
#include "recorder/gif/Picture.h"

#include <memory>
#include <optional>

namespace snip::recorder::gif {

// Gives pictures the colors that they would have in a GIF. If all of them have one table, only what is
// different from the last one is painted, as in the GIF.
class ColorReducer {
public:
    explicit ColorReducer(std::shared_ptr<const Palette> palette) : palette_(std::move(palette)) {}

    // Outside of `changed` it has to be the same as the last one. The first one is new everywhere.
    void reduce(Image& image, const Area& changed);
    void reduce(Image& image) { reduce(image, {.right = image.width(), .bottom = image.height()}); }

private:
    struct Pictures {
        Picture before;
        Picture wanted;
        Picture shown;
    };

    // Each picture has a table of its own.
    void reduceAlone(Image& image);

    std::shared_ptr<const Palette> palette_;
    std::optional<Pictures> pictures_;
    Area missed_;  // of `wanted`, which was the last but one
    std::optional<NearestColors> nearest_;
};

}  // namespace snip::recorder::gif
