#pragma once

#include "recorder/editor/FinishedGif.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace snip::recorder::editor {

// What each frame of a clip takes in its GIF, going by the one that was written last. Until the new one is
// there, a frame that was in that one has the size that it had. Nothing for the others.
class FrameSizes {
public:
    // False if everything is as it was.
    bool follow(const Clip& clip, const std::shared_ptr<const FinishedGif::Known>& known);

    [[nodiscard]] std::optional<std::uint64_t> of(std::size_t frame) const noexcept;
    // All of these together. Nothing if one of them isn't known.
    [[nodiscard]] std::optional<std::uint64_t> of(const std::vector<FrameRange>& frames) const noexcept;
    // Compared to the largest one, from 0 to 1. The first frame doesn't count for that, since it always has
    // the whole picture.
    [[nodiscard]] double share(std::size_t frame) const noexcept;
    [[nodiscard]] bool areOld() const noexcept { return areOld_; }

private:
    Clip clip_;
    std::shared_ptr<const FinishedGif::Known> known_;
    std::vector<std::optional<std::uint64_t>> bytes_;
    std::uint64_t most_ = 0;
    bool areOld_ = false;
};

}  // namespace snip::recorder::editor
