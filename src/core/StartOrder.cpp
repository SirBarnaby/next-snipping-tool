#include "core/StartOrder.h"

#include "core/Number.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <utility>

namespace snip {

namespace {

using To = StartOrder::Give::To;
constexpr std::pair<const wchar_t*, To> GiveWords[] = {{ShareWord, To::Share}, {PrintWord, To::Print}, {OpenWithWord, To::OpenWith}};

}  // namespace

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
                if (order.handles.empty() && i + 1 < words.size() && !words[i + 1].empty() && !words[i + 1].starts_with(L"--")) {
                    order.gif.file = words[++i];
                    if (const auto stamp = i + 2 < words.size() ? readNumber(words[i + 1]) : std::nullopt) {
                        order.gif.saved = {.place = words[i + 2], .stamp = *stamp};
                        i += 2;
                    }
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
        } else if (const auto to = std::ranges::find(GiveWords, words[i], [](const auto& each) { return std::wstring_view(each.first); });
                   to != std::end(GiveWords)) {
            if (i + 1 < words.size() && !words[i + 1].empty() && !words[i + 1].starts_with(L"--")) {
                order.as = StartOrder::As::Give;
                order.give = {.to = to->second, .file = words[++i]};
                if (const auto window = i + 1 < words.size() ? readNumber(words[i + 1]) : std::nullopt) {
                    order.give.window = *window;
                    ++i;
                }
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

namespace {

// Names of files can't have quotation marks in them, and never end in a backslash.
std::wstring wordsWith(const wchar_t* word, std::uint64_t number, const std::wstring& file, const SavedFile& saved) {
    std::wstring words = std::wstring(word) + L" " + std::to_wstring(number) + L" \"" + file + L"\"";
    if (!saved.place.empty()) {
        words += L" " + std::to_wstring(saved.stamp) + L" \"" + saved.place + L"\"";
    }
    return words;
}

}  // namespace

std::wstring wordsFor(const StartOrder::Give& give) {
    const wchar_t* const word = std::ranges::find(GiveWords, give.to, &std::pair<const wchar_t*, To>::second)->first;
    return std::wstring(word) + L" \"" + give.file + L"\" " + std::to_wstring(give.window);
}

std::wstring wordsFor(std::uint64_t recording, const StartOrder::Gif& gif) {
    return wordsWith(EditorWord, recording, gif.file, gif.saved);
}

std::wstring wordsFor(const StartOrder::Snip& snip) {
    std::wstring words = wordsWith(DrawWord, snip.taken, snip.file, snip.saved);
    if (snip.isChanged) {
        words += L" " + std::wstring(ChangedWord);
    }
    return words;
}

}  // namespace snip
