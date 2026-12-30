#pragma once

#include "link/Message.h"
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
    Clip clip;                   // as it was recorded
    std::optional<Clip> edited;  // as an editor before this one has left it
    std::uint64_t gifBytes = 0;  // of the GIF that the app has, which shows latest()
    std::vector<std::uint64_t> frameBytes = {};  // what each frame of latest() takes in it. Empty if nobody knows
    std::uint64_t number = 0;    // see newRecordingNumber()
    link::Message::Saved saved;

    [[nodiscard]] const Clip& latest() const noexcept { return edited ? *edited : clip; }
};

// The list makes no sense. It comes from the app itself, so this should never happen, but the
// editor must not crash over it.
class ListError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Where a packed tile is in the file with the pictures.
using PlaceOf = std::function<std::uint64_t(const std::byte* tile)>;

// The recording as a list of bytes. The pictures aren't in it, only their places in the file. What
// was edited is a list of its own, see below.
[[nodiscard]] std::vector<std::byte> packRecording(const Recording& recording, const PlaceOf& placeOf);

// The other way around. `pictures` is the whole file, and must stay as long as the clip. New
// pictures go into `blocks`. Throws ListError unless everything in the list can be used: a wrong
// place in the file gives a wrong picture, but nothing outside the file is ever read.
[[nodiscard]] Recording unpackRecording(std::span<const std::byte> list, std::span<const std::byte> pictures,
                                        std::unique_ptr<BlockSource> blocks);

// The way back: what an editor has made of the recording, for the next one. It goes on from what is
// in `recorded`, so only pictures that aren't there take room. Freezing makes such pictures, and
// their new tiles are in a file of the editor's own. PlaceOf adds this to a place in that file.
inline constexpr std::uint64_t InEditedFile = std::uint64_t{1} << 63;
[[nodiscard]] std::vector<std::byte> packEdited(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes,
                                                const std::vector<std::uint64_t>& frameBytes, const PlaceOf& placeOf);

// Adds that to the recording it was made from. `recorded` is the file from unpackRecording(), and
// `edited` that of the editor before. Tiles are copied out of it, so it can go afterwards, and
// there are never more than these two. Throws ListError as above, and what the store throws.
void unpackEdited(Recording& recording, std::span<const std::byte> list, std::span<const std::byte> recorded,
                  std::span<const std::byte> edited);

}  // namespace snip::recorder::editor
