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
                for (std::optional<std::uint64_t> handle; i + 1 < words.size() && (handle = readNumber(words[i + 1])); ++i) {
                    order.handles.push_back(*handle);
                }
            }
        } else if (words[i] == DrawWord && i + 2 < words.size()) {
            // Number, picture, and then the saved file with its stamp if there is one
            const auto taken = readNumber(words[i + 1]);
            const auto stamp = i + 4 < words.size() ? readNumber(words[i + 3]) : std::nullopt;
            if (taken.value_or(0) != 0 && !words[i + 2].empty()) {
                order.as = StartOrder::As::Drawing;
                order.snip = {.taken = *taken, .file = words[i + 2], .saved = {}};
                if (stamp) {
                    order.snip.saved = {.place = words[i + 4], .stamp = *stamp};
                }
                i += stamp ? 4 : 2;
            }
        } else if (words[i] == NewWord) {
            order.isNew = order.isFromSetup = true;
        } else if (words[i] == UpdatedWord) {
            order.isQuiet = order.isFromSetup = true;
        } else if (words[i] == SaveRestWord) {
            order.as = StartOrder::As::SaveRest;
        } else if (words[i] == EndWord) {
            order.as = StartOrder::As::End;
        } else if (words[i] == CleanUpWord) {
            order.as = StartOrder::As::CleanUp;
        } else if (words[i] == ChangedWord) {
            order.snip.isChanged = true;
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

std::wstring wordsFor(const StartOrder::Snip& snip) {
    // Names of files can't have quotation marks in them, and never end in a backslash.
    std::wstring words = std::wstring(DrawWord) + L" " + std::to_wstring(snip.taken) + L" \"" + snip.file + L"\"";
    if (!snip.saved.place.empty()) {
        words += L" " + std::to_wstring(snip.saved.stamp) + L" \"" + snip.saved.place + L"\"";
    }
    if (snip.isChanged) {
        words += L" " + std::wstring(ChangedWord);
    }
    return words;
}

}  // namespace snip
