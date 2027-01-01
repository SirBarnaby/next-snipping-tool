#pragma once

#include "core/FileNames.h"
#include "core/Saving.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace snip::files {

// When something was taken, for the file's own time and for its name.
struct Moment {
    std::uint64_t fileTime = 0;  // as Windows keeps it, in steps of 100 ns
    WallTime wall;

    [[nodiscard]] static Moment now() noexcept;
    [[nodiscard]] static Moment at(std::uint64_t fileTime) noexcept;
};

inline constexpr std::uint64_t Hour = 60ull * 60 * 10'000'000;  // in such steps
inline constexpr std::uint64_t Day = 24 * Hour;

// Puts bytes into a new file and closes it. Returns Windows' error, or 0. A test can put
// something else in its place, such as a full disk.
using WriteNew = std::function<DWORD(const std::wstring& path, std::span<const std::byte> bytes)>;
[[nodiscard]] DWORD writeNew(const std::wstring& path, std::span<const std::byte> bytes) noexcept;

// Nothing if it can't be read.
[[nodiscard]] std::optional<std::vector<std::byte>> readWhole(const std::wstring& path);

// Gives a file another name. Waits for a moment if somebody has it open, such as a virus scanner that looks
// at everything new. Without MOVEFILE_REPLACE_EXISTING it fails if anything has that name.
[[nodiscard]] DWORD moveFile(const std::wstring& from, const std::wstring& to, DWORD how = 0);
// Puts a file in the place of one that is there. Keeps what else belongs to that, such as who may read it.
[[nodiscard]] DWORD replaceFile(const std::wstring& path, const std::wstring& with);

// The names of the files in a folder that fit a pattern, such as "*.png", in order.
[[nodiscard]] std::vector<std::wstring> filesIn(const std::wstring& folder, const std::wstring& pattern = L"*");
[[nodiscard]] std::wstring pathIn(const std::wstring& folder, const std::wstring& name);

struct Written {
    DWORD error = ERROR_SUCCESS;
    std::wstring path;  // the name it got, if it worked
};
// Puts bytes into a folder under the wanted name or, if that is taken, the next free one. The
// file shows up whole or not at all, and none that is there is ever touched.
[[nodiscard]] Written writeInto(const std::wstring& folder, const std::wstring& stem, const std::wstring& ending,
                                std::span<const std::byte> bytes, std::uint64_t fileTime, const WriteNew& write);
// Puts bytes in the place of a file. If anything goes wrong, also with the power, one of the two
// is there and whole.
[[nodiscard]] Written writeOver(const std::wstring& path, std::span<const std::byte> bytes, std::uint64_t fileTime,
                                const WriteNew& write);

// What a file is called, beside its place, until it is whole.
[[nodiscard]] std::wstring unfinishedName(const std::wstring& path);
// Removes what a crash has left of this file: the half-written one beside its place.
void removeUnfinished(const std::wstring& path);

// When a file was last written, or 0 if there is none.
[[nodiscard]] std::uint64_t stampOf(const std::wstring& path) noexcept;
[[nodiscard]] std::uint64_t sizeOf(const std::wstring& path) noexcept;

// What an error means to a person who wants to save there.
[[nodiscard]] SaveFailure reasonFor(DWORD error, const std::wstring& folder) noexcept;

// Every file we are still writing has this ending. OneDrive and others leave such files alone.
inline constexpr wchar_t UnfinishedEnding[] = L".tmp";

}  // namespace snip::files
