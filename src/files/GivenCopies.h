#pragma once

#include "files/Disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace snip::files {

// Copies of pictures for other programs, as to share or print them, or to open them in Paint. Such a program can save
// over what it got, so a file that we still need is never given away itself. These lie in a folder of their own inside
// ours, for a day, and can't be changed: a program that wants to asks for another name.

inline constexpr wchar_t GivenFolder[] = L"Opened";  // in our own folder

// `name` is what others see, with its ending. If the same picture lies there already under that name, that one is
// given once more. Any thread, any process of ours.
[[nodiscard]] Written giveCopy(const std::wstring& ownFolder, const std::wstring& name, std::span<const std::byte> bytes,
                               const WriteNew& write = writeNew);

// Removes those that are older than this, in steps of 100 ns. What can be changed was saved there by somebody and stays.
void cleanGiven(const std::wstring& ownFolder, std::uint64_t age);

}  // namespace snip::files
