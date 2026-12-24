#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "core/Saving.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace snip {

// A snip or a GIF that can be brought back, also after the app was started again.
struct RecentSnip {
    SnipNumber number = 0;        // each start of the app gives a new one, so it isn't written down
    std::uint64_t recording = 0;  // 0 for a snip
    std::uint64_t taken = 0;      // when, as Windows keeps the time of files
    std::wstring stem;            // its name without the ending
    std::wstring ownFile;         // our own copy, or empty
    // All of our copies, since one of them may show what was hidden later. They have to go with it.
    std::vector<std::wstring> versions;
    SavedFile saved;
    Rect place;                   // where on the desktop it was

    friend bool operator==(const RecentSnip&, const RecentSnip&) = default;
};

inline constexpr std::size_t RecentInMenu = 10;
// Some more are remembered, since files can be deleted.
inline constexpr std::size_t RecentRemembered = 2 * RecentInMenu;

// The list as it lies in our own folder. Of our own copies it has only the names.
[[nodiscard]] std::wstring write(const std::vector<RecentSnip>& all);
// Leaves out whatever makes no sense.
[[nodiscard]] std::vector<RecentSnip> readRecent(std::wstring_view words);

// One line of the menu.
struct RecentLine {
    SnipNumber snip = 0;
    std::wstring words;
    std::shared_ptr<const Image> picture;  // a small one, or null

    friend bool operator==(const RecentLine&, const RecentLine&) = default;
};
// "9:15 PM" or "GIF, yesterday, 9:15 PM"
[[nodiscard]] std::wstring recentWords(bool isGif, bool isYesterday, const std::wstring& time);

}  // namespace snip
