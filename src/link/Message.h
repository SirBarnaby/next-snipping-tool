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
        UseFolder,    // to the app: snips go into `file` from now on

        // From the editor. `file` is finished and closed, and lies in the app's own folder. Once
        // the app has taken the message, that file is the app's. `saved` is what the app last
        // answered, since an app that was started again doesn't know it any more.
        SaveGif,
        CopyGif,

        // The app's answers, when it is done. `saved` is where the GIF is now.
        GifSaved,
        GifCopied,
        // See `why`. From the app: it keeps the file and tries again. From an editor whose window
        // is hidden already: the new GIF couldn't be written, and the one before is untouched.
        GifNotSaved,

        // To an editor whose window is hidden, or behind others. Its changes are still there. Call
        // letComeForward() first.
        ShowEditor,
        // To an editor that has said GifNotSaved: drop the changes and end without asking. Only
        // for when the card about that is closed.
        EndEditor,
    };

    What what{};
    std::uint64_t recording = 0;  // the one that the editor was opened for
    SaveFailure why{};
    std::wstring file;

    // The GIF as the app saved it.
    struct Saved {
        std::wstring place;       // empty if it has no file yet
        std::uint64_t stamp = 0;  // when that file was written, as Windows tells it. With another
                                  // stamp it is another file, which must not be written over
        friend bool operator==(const Saved&, const Saved&) = default;
    } saved;

    friend bool operator==(const Message&, const Message&) = default;
};

[[nodiscard]] std::vector<std::byte> pack(const Message& message);
// Nothing if it isn't one of ours, or comes from another version of the app.
[[nodiscard]] std::optional<Message> unpack(std::span<const std::byte> bytes);

}  // namespace snip::link
