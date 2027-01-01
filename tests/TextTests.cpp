// Holds the text to the product's own rules, so that no slip reaches a person.

#include "Check.h"
#include "text/Text.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using snip::Text;
using snip::text;

namespace {

const std::vector<std::pair<const char*, Text>> All{
#define SNIP_TEXT(name, words) {#name, Text::name},
#include "text/English.inc"
#undef SNIP_TEXT
};

void complain(const char* name, const char* why) {
    std::fprintf(stderr, "%s: ", name);
    snip::test::check(false, why, "English.inc", 0);
}

std::vector<std::wstring> wordsOf(std::wstring_view line) {
    std::vector<std::wstring> words(1);
    for (const wchar_t letter : line) {
        if (std::iswalpha(static_cast<std::wint_t>(letter)) || letter == L'\'' || letter == L'+') {
            words.back() += letter;
        } else if (!words.back().empty()) {
            words.emplace_back();
        }
    }
    if (words.back().empty()) {
        words.pop_back();
    }
    return words;
}

std::wstring lower(std::wstring word) {
    std::ranges::transform(word, word.begin(), [](wchar_t letter) { return static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(letter))); });
    return word;
}

void usesNoForbiddenWords() {
    const std::set<std::wstring> never{
        // another word is used for the same thing
        L"capture", L"captures", L"screenshot", L"screenshots", L"image", L"images", L"destination", L"target", L"toast",
        L"thumbnail", L"overlay", L"header", L"hud", L"hotkey", L"hotkeys", L"enable", L"enabled", L"disable",
        L"disabled", L"select", L"configure", L"user", L"users",
        // for developers only
        L"hook", L"buffer", L"cache", L"process", L"thread", L"api", L"encoder", L"dpi", L"gpu", L"fallback", L"default",
        L"debug", L"error", L"invalid", L"failed",
        // selling, or chatting
        L"seamless", L"seamlessly", L"effortless", L"effortlessly", L"powerful", L"blazing", L"smart", L"enhance",
        L"enhanced", L"unlock", L"supercharge", L"ease", L"oops", L"please", L"sorry", L"successfully", L"we", L"our"};
    for (const auto& [name, id] : All) {
        for (const std::wstring& word : wordsOf(text(id))) {
            if (never.contains(lower(word))) {
                complain(name, "has a word the app never uses");
            }
        }
    }
}

void isPlainlyWritten() {
    const std::set<std::wstring> names{L"GIF", L"GIFs", L"Explorer", L"GifCam", L"Windows", L"Windows'", L"PC", L"I", L"Win+Shift+S", L"Narrator", L"File", L"Ctrl+scroll", L"Win", L"Ctrl", L"Alt", L"Shift", L"R", L"C", L"F", L"X", L"Y"};
    for (const auto& [name, id] : All) {
        const std::wstring_view line = text(id);
        CHECK(!line.empty());
        if (!std::ranges::all_of(line, [](wchar_t letter) { return letter >= L' ' && letter <= L'~'; })) {
            complain(name, "has a long dash, a curly quote or another unusual character");
        }
        if (line.find(L'!') != line.npos || line.find(L"  ") != line.npos || line.find(L" - ") != line.npos ||
            line.starts_with(L' ') || line.ends_with(L' ')) {
            complain(name, "has an exclamation mark, a dash or a stray space");
        }
        // Capitals only at the start of a sentence, and in names. The app's own is written with them throughout.
        const bool isName = id == Text::AppName;
        bool starts = true;
        std::size_t place = 0;
        for (const std::wstring& word : wordsOf(line)) {
            place = line.find(word, place);
            // Or right after a quotation mark, where the name of a command stands.
            starts = place == 0 || line[place - 1] == L'"' || (place >= 2 && line[place - 2] == L'.');
            if (!starts && !isName && std::iswupper(static_cast<std::wint_t>(word.front())) && !names.contains(word)) {
                complain(name, "has a capital inside a sentence");
            }
            place += word.size();
        }
        // A line with a stop is a sentence, and a sentence has a stop at its end.
        const bool hasStop = line.find(L". ") != line.npos;
        if (hasStop && !line.ends_with(L'.')) {
            complain(name, "has a sentence without its stop");
        }
    }
}

void hasSoundPlaces() {
    for (const auto& [name, id] : All) {
        const std::wstring_view line = text(id);
        std::set<wchar_t> used;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == L'}') {
                complain(name, "has a brace on its own");
            }
            if (line[i] == L'{') {
                if (i + 2 >= line.size() || line[i + 1] < L'0' || line[i + 1] > L'9' || line[i + 2] != L'}') {
                    complain(name, "has a place that is not like {0}");
                    break;
                }
                used.insert(line[i + 1]);
                i += 2;
            }
        }
        if (!used.empty() && static_cast<std::size_t>(*used.rbegin() - L'0') + 1 != used.size()) {
            complain(name, "leaves out a number between its places");
        }
    }
}

void putsValuesIn() {
    CHECK(text(Text::SavedOther, {L"7", L"Client work"}) == L"7 saved to Client work");
    CHECK(text(Text::SavedOne, {L"{1} & 100%"}) == L"Saved to {1} & 100%");  // a folder may have any name
    CHECK(snip::test::throws<std::invalid_argument>([] { (void)text(Text::SavedOther, {L"7"}); }));
    CHECK(snip::countedText(1, Text::SavedOne, Text::SavedOther, L"Receipts") == L"Saved to Receipts");
    CHECK(snip::countedText(12, Text::SavedOne, Text::SavedOther, L"Receipts") == L"12 saved to Receipts");
    CHECK(snip::countedText(1, Text::WaitingOne, Text::WaitingOther) == L"1 not saved yet");
}

}  // namespace

int main() {
    usesNoForbiddenWords();
    isPlainlyWritten();
    hasSoundPlaces();
    putsValuesIn();
    return snip::test::checkResult();
}
