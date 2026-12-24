#include "recorder/editor/GifClip.h"

#include "recorder/gif/GifFrames.h"
#include "recorder/gif/GifRepair.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <utility>

namespace snip::recorder::editor {

std::optional<GifClip> clipOf(const std::filesystem::path& gif, std::unique_ptr<BlockSource> blocks,
                              const std::function<void(const Image& first)>& begun, const std::stop_token& stop) {
    gif::GifFrames frames(gif);
    const Image& first = frames.picture(0);
    begun(first);
    GifClip result;
    Clip& clip = result.clip;
    clip.store = std::make_shared<PictureStore>(first.width(), first.height(), std::move(blocks));
    clip.view.crop = clip.store->area();
    for (std::size_t i = 0; i < frames.delays().size(); ++i) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        StoredPicture picture = clip.store->add(frames.picture(i));
        const Hundredths delay = std::max(frames.delays()[i], ShortestDelay);
        if (!clip.frames.empty() && *clip.frames.back().picture == picture) {
            clip.frames.back().delay += delay;  // a very long one is several in the file
        } else {
            clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(std::move(picture)), .pointer = {}, .delay = delay});
        }
    }
    std::ifstream file(gif, std::ios::binary);
    result.isWhole = !frames.isDamaged() && gif::isComplete(file);
    result.bytes = std::filesystem::file_size(gif);
    return result;
}

}  // namespace snip::recorder::editor
