#pragma once

#include "files/Disk.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace snip::files {

// Copies of pictures for other programs, as to share or print them, or to open them in Paint. Such a program can save
// over what it got, so a file that we still need is never given away itself. These lie in a folder of their own inside
// ours and can't be changed: a program that wants to asks for another name.
//
// A person may save pictures of their own beside them. So each of ours has a note in our folder that says how it was
// written, and only what still fits its note is ever removed. All of it may be called on any thread, in any process of ours.

inline constexpr wchar_t GivenFolder[] = L"Opened";  // in our own folder
inline constexpr wchar_t GivenNote[] = L".given";    // after the name of the copy, in our own folder

// Another program may still read a copy for as long as this, such as while somebody chooses whom to send it to.
inline constexpr std::uint64_t ShortestGiven = Hour;

// `name` is what others see, with its ending. One that is too long is cut. If the same picture lies there already under
// that name, that one is given once more. It may be removed after `lasts`, which is never less than the shortest.
[[nodiscard]] Written giveCopy(const std::wstring& ownFolder, const std::wstring& name, std::span<const std::byte> bytes,
                               std::uint64_t lasts = Day, const WriteNew& write = writeNew);

// Removes those whose time is over.
void cleanGiven(const std::wstring& ownFolder);
// The person has deleted this picture or hidden something in it. What others got of it goes too, as soon as they have
// certainly read it. `stem` is its name, and a number may follow it.
void dropGiven(const std::wstring& ownFolder, const std::wstring& stem);
// Before the program is removed: all of them, whatever their time. Tries for a while if somebody has one open. True if
// something else is left there, which is the person's own.
[[nodiscard]] bool removeGiven(const std::wstring& ownFolder);

}  // namespace snip::files
