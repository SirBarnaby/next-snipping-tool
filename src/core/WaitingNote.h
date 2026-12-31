#pragma once

#include "core/Saving.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace snip {

// Lies beside a file of our own that is still to be saved somewhere, and says where. It is
// written before the file itself and removed once the file is saved, so a crash at any moment
// loses nothing.
struct WaitingNote {
    Folder folder;
    std::wstring stem;            // the name it is to get, without the ending
    std::uint64_t fileTime = 0;  // when it was taken
    // The recorder's own number for a GIF, or 0. It stands here and not in the file's name,
    // because the name is what people see when they paste the file.
    std::uint64_t recording = 0;
    std::wstring ending = {};  // of its file, such as ".jpg", if that isn't the one of our own copy

    friend bool operator==(const WaitingNote&, const WaitingNote&) = default;
};

[[nodiscard]] std::wstring write(const WaitingNote& note);
// Nothing if it makes no sense, as when the PC went off while it was written.
[[nodiscard]] std::optional<WaitingNote> readNote(std::wstring_view words);

}  // namespace snip
