#include "recorder/editor/FrameSizes.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace snip::recorder::editor {

bool FrameSizes::follow(const Clip& clip, const std::shared_ptr<const FinishedGif::Known>& known) {
    if (known == known_ && clip == clip_) {
        return false;
    }
    clip_ = clip;
    known_ = known;
    std::vector<std::optional<std::uint64_t>> next(clip.frames.size());
    areOld_ = false;
    if (known && known->written.frameBytes.size() == known->clip.frames.size()) {
        const std::vector<ClipFrame>& frames = known->clip.frames;
        const std::vector<std::uint64_t>& bytes = known->written.frameBytes;
        areOld_ = clip != known->clip;
        if (!areOld_) {
            std::ranges::copy(bytes, next.begin());
        } else {
            std::unordered_map<const StoredPicture*, std::uint64_t> had;
            for (std::size_t i = 0; i < frames.size(); ++i) {
                std::uint64_t& most = had[frames[i].picture.get()];
                most = std::max(most, bytes[i]);  // the same picture again takes nothing
            }
            std::ranges::transform(clip.frames, next.begin(), [&had](const ClipFrame& frame) {
                const auto found = had.find(frame.picture.get());
                return found == had.end() ? std::nullopt : std::optional(found->second);
            });
        }
    }
    most_ = 0;
    for (std::size_t i = next.size() > 1 ? 1 : 0; i < next.size(); ++i) {
        most_ = std::max(most_, next[i].value_or(0));
    }
    bytes_ = std::move(next);
    return true;
}

std::optional<std::uint64_t> FrameSizes::of(std::size_t frame) const noexcept {
    return frame < bytes_.size() ? bytes_[frame] : std::nullopt;
}

std::optional<std::uint64_t> FrameSizes::of(const std::vector<FrameRange>& frames) const noexcept {
    std::uint64_t sum = 0;
    for (const FrameRange& range : frames) {
        for (std::size_t i = range.first; i < range.first + range.count; ++i) {
            const std::optional<std::uint64_t> bytes = of(i);
            if (!bytes) {
                return std::nullopt;
            }
            sum += *bytes;
        }
    }
    return sum;
}

double FrameSizes::share(std::size_t frame) const noexcept {
    const std::uint64_t bytes = of(frame).value_or(0);
    return bytes == 0 ? 0 : most_ == 0 ? 1 : std::min(1.0, static_cast<double>(bytes) / static_cast<double>(most_));
}

}  // namespace snip::recorder::editor
