#pragma once

#include "recorder/editor/HandOver.h"
#include "win/Handle.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// A recording, or what an editor has made of one, as two handles with which another process can only
// read it. The pictures are not copied. Their file is gone once the last process that has a handle
// to it is, however that ends.
struct SharedRecording {
    Handle pictures;
    Handle list;
};

// Throws std::system_error, or std::invalid_argument if the pictures aren't in a file.
[[nodiscard]] SharedRecording share(const Recording& recording);

// How much of the disk the pictures of a recording take, and those that an editor has made of it, if any.
[[nodiscard]] std::uint64_t bytesOnDisk(const Clip& recorded, const SharedRecording* edited) noexcept;

// In the other process. New pictures go into a file of its own in `folder`. Throws ListError or
// std::system_error. The handles aren't needed any more after this.
[[nodiscard]] Recording openShared(HANDLE pictures, HANDLE list, const std::filesystem::path& folder);

// ---- What the editor has made of it goes back to the app, which keeps it for the next editor ----

// In the editor. Both clips are those of a recording that openShared() has opened, and `gifBytes`
// is the size of the GIF of `edited`. Throws as share() does.
[[nodiscard]] SharedRecording shareEdited(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes,
                                          const std::vector<std::uint64_t>& frameBytes);
// In the app, which never looks inside: takes copies of the two handles out of the editor's process.
// Nothing if there are none. Throws std::system_error.
[[nodiscard]] std::optional<SharedRecording> takeFrom(HANDLE editor, const link::Message::Edited& edited);
// In the next editor, right after openShared(), with the same rules.
void openEdited(Recording& recording, HANDLE pictures, HANDLE list);

// Starts a program that inherits these handles and no other one, whatever else this process has
// open: two for the recording, and two more if somebody has edited it. It gets them as numbers after
// `arguments`. Returns the process.
[[nodiscard]] Handle startWith(const SharedRecording& recording, const SharedRecording* edited,
                               const std::filesystem::path& program, const std::vector<std::wstring>& arguments);

// A program and its arguments as one line, which it takes apart into the same again.
[[nodiscard]] std::wstring commandLine(const std::vector<std::wstring>& command);

// A handle that was given as a number. Null if it is none.
[[nodiscard]] Handle handleFrom(std::uint64_t number) noexcept;
// The other way around, for link::Message.
[[nodiscard]] inline std::uint64_t numberOf(HANDLE handle) noexcept { return reinterpret_cast<std::uintptr_t>(handle); }

}  // namespace snip::recorder::editor
