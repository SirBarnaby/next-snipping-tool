#pragma once

#include "recorder/editor/HandOver.h"
#include "win/Handle.h"

#include <filesystem>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// The recording as two handles that another process can inherit, and only read. The pictures are
// not copied. Their file is gone once the last process that has a handle to it is, however that
// ends.
struct SharedRecording {
    Handle pictures;
    Handle list;
};

// Throws std::system_error, or std::invalid_argument if the pictures aren't in a file.
[[nodiscard]] SharedRecording share(const Recording& recording);

// In the other process. New pictures go into a file of its own in `folder`. Throws ListError or
// std::system_error. The handles aren't needed any more after this.
[[nodiscard]] Recording openShared(HANDLE pictures, HANDLE list, const std::filesystem::path& folder);

struct Process {
    Handle handle;
    DWORD id = 0;
};

// Starts a program that inherits these two handles and no other one, whatever else this process
// has open. It gets them as numbers after `arguments`.
[[nodiscard]] Process startWith(const SharedRecording& recording, const std::filesystem::path& program,
                                const std::vector<std::wstring>& arguments);

// A program and its arguments as one line, which it takes apart into the same again.
[[nodiscard]] std::wstring commandLine(const std::vector<std::wstring>& command);

// A handle that was given as a number. Null if it is none.
[[nodiscard]] Handle handleFrom(const std::wstring& number) noexcept;

}  // namespace snip::recorder::editor
