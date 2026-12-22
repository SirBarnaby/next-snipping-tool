#pragma once

#include "recorder/gif/Area.h"
#include "recorder/gif/ColorTable.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifFormat.h"
#include "recorder/gif/Picture.h"
#include "recorder/gif/RowProgress.h"

#include <memory>

namespace snip::recorder::gif {

// Everything one frame needs, so that it can be encoded on any thread.
struct FrameTask {
    std::shared_ptr<const Picture> before;
    std::shared_ptr<const Picture> wanted;
    std::shared_ptr<Picture> shown;  // the same for all frames, which take turns row by row
    Area area;
    ColorTable shared;
    bool sharedHasAll;  // every new color is in the shared table
    std::shared_ptr<const RowProgress> previousFrame;
    std::shared_ptr<RowProgress> progress;
};

// The frame's part of the file, except its delay.
[[nodiscard]] Bytes encodeFrame(const FrameTask& frame, EncodingThreads::Workspace& workspace);

}  // namespace snip::recorder::gif
