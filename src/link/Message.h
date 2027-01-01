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
        // See `why`. From the app: it keeps the file and tries again, unless one of the two below
        // says something else. From an editor whose window
        // is hidden already: the new GIF couldn't be written, and the one before is untouched.
        GifNotSaved,

        // To an editor whose window is hidden, or behind others. Its changes are still there. Call
        // letComeForward() first.
        ShowEditor,
        // To an editor that has said GifNotSaved: drop the changes and end without asking. Only
        // for when the card about that is closed.
        EndEditor,

        // From the window for drawing, as with CopyGif: the snip is to be pinned as it looks in `file`. That is
        // what it is from now on, for its card and the menu of the pin too.
        PinSnip,
        // The app's answers. See `why`.
        SnipPinned,
        SnipNotPinned,
        // From the window for drawing, as with CopyGif, but nobody has asked for it: only if the clipboard still
        // has this snip, from before it was changed. Refused otherwise, or answered as a copy. Without a file it only
        // asks whether that is so.
        RenewCopy,
        // From the window for drawing, which is hidden now: a new snip is wanted, as with the shortcut.
        TakeSnip,
        // From the window for drawing: the person's own file in `saved` is to be opened, in a window of its own.
        OpenPicture,
        OpenGif,
        // The app's answers to these. The other one has a window of its own, or there is none. Before the second one
        // call letComeForward().
        SnipTaken,
        NoSnipTaken,
    };
    static constexpr What LastWhat = What::NoSnipTaken;

    What what{};
    std::uint64_t recording = 0;  // the one that the editor was opened for
    // It is a snip that was drawn on. All of this is the same for it, and `recording` is the moment
    // it was taken.
    bool isSnip = false;
    SaveFailure why{};
    // With the app's GifNotSaved. It was to be copied, and nobody tries that again. Without isLost
    // another program had the clipboard, so `why` says nothing.
    bool isCopy = false;
    // The app couldn't even keep the file, so the changes are only where they were made.
    bool isLost = false;
    // With SaveGif: something is hidden in it that nobody should see. Once it is saved, nothing from
    // before may be kept.
    bool hides = false;
    // With SaveGif: the GIF that the editor was opened with breaks off, and this one was made of what is there.
    // So it must not go over that one, wherever that is by now.
    bool isPart = false;
    // With SaveGif: the file that the person chose for it, with its whole path. It takes the place of one that is
    // there, since Windows has asked about that. Empty if the app is to decide.
    std::wstring target;
    std::wstring file;

    using Saved = SavedFile;
    Saved saved;  // the GIF as the app saved it

    // With SaveGif: what the editor has made of the recording, so that the next one goes on from
    // there. Two handles of its process as numbers, which are good until it has the answer. 0 if
    // there are none.
    struct Edited {
        std::uint64_t pictures = 0;
        std::uint64_t list = 0;

        friend bool operator==(const Edited&, const Edited&) = default;
    } edited;

    friend bool operator==(const Message&, const Message&) = default;
};

[[nodiscard]] std::vector<std::byte> pack(const Message& message);
// Nothing if it isn't one of ours, or comes from another version of the app.
[[nodiscard]] std::optional<Message> unpack(std::span<const std::byte> bytes);

}  // namespace snip::link
