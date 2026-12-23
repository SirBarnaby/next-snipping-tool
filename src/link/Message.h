#pragma once

#include "core/Saving.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace snip::link {

// What the app, the settings window and the GIF editor say to each other. Settings themselves
// don't go this way: they are in the registry, and everyone hears of a change there.
struct Message {
    enum class What : std::uint32_t {
        ComeForward,  // to a window that is open already

        // From the editor. The file is finished and closed, and lies in the app's own folder. Once
        // the app has taken the message, the file is the app's.
        SaveGif,
        CopyGif,

        // The app's answers, when it is done. `file` is where the GIF is now.
        GifSaved,
        GifCopied,
        GifNotSaved,  // see `why`. The app keeps the file and tries again
    };

    What what{};
    std::uint64_t recording = 0;  // the one that the editor was opened for
    SaveFailure why{};
    std::wstring file;

    friend bool operator==(const Message&, const Message&) = default;
};

[[nodiscard]] std::vector<std::byte> pack(const Message& message);
// Nothing if it isn't one of ours, or comes from another version of the app.
[[nodiscard]] std::optional<Message> unpack(std::span<const std::byte> bytes);

}  // namespace snip::link
