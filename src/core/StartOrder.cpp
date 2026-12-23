#include "core/StartOrder.h"

#include "core/Number.h"

namespace snip {

StartOrder readStartOrder(std::span<const std::wstring> words) {
    StartOrder order;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] == QuietWord) {
            order.isQuiet = true;
        } else if (words[i] == SettingsWord) {
            order.as = StartOrder::As::Settings;
        } else if (words[i] == EditorWord && i + 1 < words.size()) {
            if (const std::uint64_t recording = readNumber(words[i + 1]).value_or(0)) {
                order.as = StartOrder::As::Editor;
                order.recording = recording;
                ++i;
                if (i + 2 < words.size()) {
                    order.pictures = words[++i];
                    order.list = words[++i];
                }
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
