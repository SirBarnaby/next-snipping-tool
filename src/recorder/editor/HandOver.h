#pragma once

#include "recorder/Clip.h"
#include "recorder/PictureStore.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// What the editor, which is a process of its own, gets to know about a recording.
struct Recording {
    Clip clip;                 // as it is saved
    std::uint64_t gifBytes = 0;
    std::wstring gifPath;      // empty if it is only on the clipboard
    std::wstring appAddress;   // where the app listens
};

// The list makes no sense. It comes from the app itself, so this should never happen, but the
// editor must not crash over it.
class ListError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Where a packed tile is in the file with the pictures.
using PlaceOf = std::function<std::uint64_t(const std::byte* tile)>;

// The recording as a list of bytes. The pictures aren't in it, only their places in the file.
[[nodiscard]] std::vector<std::byte> packRecording(const Recording& recording, const PlaceOf& placeOf);

// The other way around. `pictures` is the whole file, and must stay as long as the clip. New
// pictures go into `blocks`. Throws ListError unless everything in the list can be used: a wrong
// place in the file gives a wrong picture, but nothing outside the file is ever read.
[[nodiscard]] Recording unpackRecording(std::span<const std::byte> list, std::span<const std::byte> pictures,
                                        std::unique_ptr<BlockSource> blocks);

}  // namespace snip::recorder::editor
