#pragma once

#include "recorder/Area.h"
#include "recorder/gif/ColorCounter.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/LzwPacker.h"
#include "recorder/gif/NearestColors.h"
#include "recorder/gif/Palette.h"
#include "recorder/gif/Picture.h"
#include "recorder/gif/RowProgress.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace snip::recorder::gif {

// Everything one frame needs, so that it can be encoded on any thread.
struct FrameTask {
    std::shared_ptr<const Picture> before;
    std::shared_ptr<const Picture> wanted;
    std::shared_ptr<Picture> shown;  // the same for all frames, which take turns row by row
    Area area;
    ColorTable shared;
    bool sharedHasAll;  // every new color is in the shared table
    std::size_t most = ColorTable::MostColors;  // in a table of its own. None if it may not have one
    Closeness closeness;
    std::shared_ptr<const RowProgress> previousFrame;
    std::shared_ptr<RowProgress> progress;
};

// Encodes one frame after the other. Each thread keeps its own, because it is big.
class FrameEncoder {
public:
    // The frame's part of the file, except its delay.
    [[nodiscard]] Bytes encode(const FrameTask& frame);

private:
    ColorCounter colors_;
    ValueDistances distances_;
    std::vector<Rgb> only_;  // the only table, if the last frame had no other. Then the distances are for it
    std::optional<NearestColors> nearestInOnly_;
    LzwPacker packer_;
};

}  // namespace snip::recorder::gif
