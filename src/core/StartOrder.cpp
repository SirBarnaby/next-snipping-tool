#include "core/StartOrder.h"

#include <algorithm>

namespace snip {

namespace {

// Nothing but digits, and not too large. 0 is no recording.
std::uint64_t readNumber(const std::wstring& word) {
    constexpr std::size_t Longest = 18;  // digits that always fit
    if (word.empty() || word.size() > Longest ||
        !std::ranges::all_of(word, [](wchar_t letter) { return letter >= L'0' && letter <= L'9'; })) {
        return 0;
    }
    std::uint64_t number = 0;
    for (const wchar_t digit : word) {
        number = number * 10 + static_cast<std::uint64_t>(digit - L'0');
    }
    return number;
}

}  // namespace

StartOrder readStartOrder(std::span<const std::wstring> words) {
    StartOrder order;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] == QuietWord) {
            order.isQuiet = true;
        } else if (words[i] == SettingsWord) {
            order.as = StartOrder::As::Settings;
        } else if (words[i] == EditorWord && i + 1 < words.size()) {
            if (const std::uint64_t recording = readNumber(words[i + 1])) {
                order.as = StartOrder::As::Editor;
                order.recording = recording;
                ++i;
            }
        } else if (words[i] == FolderWord && i + 1 < words.size() && !words[i + 1].empty()) {
            order.folder = words[++i];
            // File Explorer puts quotation marks around "C:\\", and the rules for command lines make
            // C:" of that.
            if (order.folder.back() == L'"') {
                order.folder.back() = L'\\';
            }
            order.isQuiet = true;
        }
    }
    return order;
}

}  // namespace snip
