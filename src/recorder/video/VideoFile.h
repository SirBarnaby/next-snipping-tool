#pragma once

#include "recorder/Clip.h"

#include <filesystem>
#include <stop_token>

namespace snip::recorder::video {

// Whether this Windows can write videos. Some editions come without the parts for it.
[[nodiscard]] bool canWriteVideos() noexcept;

// Writes a clip as a new MP4 with H.264, which plays everywhere. It has all the colors that were recorded, as light,
// gray or black and white as in the GIF, and each frame shows for as long as there.
// Returns false if it was told to stop. Throws std::system_error with Windows' reason. In both cases there is no file.
[[nodiscard]] bool writeVideo(const Clip& clip, const std::filesystem::path& file, const std::stop_token& stop);

}  // namespace snip::recorder::video
