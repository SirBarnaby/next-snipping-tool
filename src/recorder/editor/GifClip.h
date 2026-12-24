#pragma once

#include "core/Image.h"
#include "recorder/Clip.h"
#include "recorder/PictureStore.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>

namespace snip::recorder::editor {

// A finished GIF as a clip again, for when the pictures that it was made of are gone. The pointer is a
// part of its pictures.
struct GifClip {
    Clip clip;
    std::uint64_t bytes = 0;  // of the file
    // If not, the file breaks off or is damaged, and this is what a viewer shows of it.
    bool isWhole = false;
};

// Reads all of it, which can take a while. `begun` gets the first frame. Nothing if it was told to stop.
// Throws what gif::GifFrames and the blocks throw. For a thread on which COM is initialized.
[[nodiscard]] std::optional<GifClip> clipOf(const std::filesystem::path& gif, std::unique_ptr<BlockSource> blocks,
                                            const std::function<void(const Image& first)>& begun, const std::stop_token& stop);

}  // namespace snip::recorder::editor
