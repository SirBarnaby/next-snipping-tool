#pragma once

#include "recorder/Clip.h"

#include <string>

namespace snip::recorder::video {

// Whether this Windows can write videos. Some editions come without the parts for it.
[[nodiscard]] bool canWriteVideos() noexcept;

// Saves a clip as an MP4 with H.264, which plays everywhere. It has all the colors that were recorded, as light,
// gray or black and white as in the GIF, and each frame shows for as long as there.
// It shows up whole or not at all, and a file that is there stays until then. Throws std::system_error with Windows'
// reason.
void saveVideo(const Clip& clip, const std::wstring& file);

}  // namespace snip::recorder::video
