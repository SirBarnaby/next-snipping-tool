#pragma once

#include "recorder/Clip.h"
#include "recorder/PictureStore.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <stop_token>

namespace snip::recorder {

// Writes an edited clip as a GIF. Returns false if it was told to stop, which leaves the file
// unfinished. An exception thrown by the sink comes out of here.
bool writeGif(const PictureStore& store, const Clip& clip, gif::GifSink& sink,
              gif::EncodingThreads& threads, const std::stop_token& stop);

}  // namespace snip::recorder
