// Every icon in the source must be in Windows' icon font. One that isn't shows as an empty box, and nothing
// else would notice. Reads the source itself, so no icon has to be added to a list.

#include "Check.h"
#include "theme/Look.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

namespace fs = std::filesystem;

// Each letter, and a file that uses it.
using Letters = std::map<wchar_t, std::wstring>;

// Icons are in the part of Unicode that fonts fill as they like.
constexpr bool isIcon(unsigned letter) { return letter >= 0xE000 && letter <= 0xF8FF; }

int digitOf(char letter) {
    constexpr std::string_view Digits = "0123456789ABCDEF";
    const char upper = letter >= 'a' && letter <= 'f' ? static_cast<char>(letter - 'a' + 'A') : letter;
    const std::size_t place = Digits.find(upper);
    return place == std::string_view::npos ? -1 : static_cast<int>(place);
}

// The number that begins there, if it has exactly four digits. Colors have six.
std::optional<unsigned> fourDigits(std::string_view text) {
    unsigned number = 0;
    std::size_t count = 0;
    for (; count < text.size() && digitOf(text[count]) >= 0; ++count) {
        number = count < 4 ? number * 16 + static_cast<unsigned>(digitOf(text[count])) : number;
    }
    return count == 4 ? std::optional(number) : std::nullopt;
}

// They are written in three ways: as a number, in words, and in markup.
void addIconsOf(std::string_view source, const std::wstring& file, Letters& icons) {
    for (const std::string_view before : {"0x", "\\u", "&#x"}) {
        for (std::size_t at = source.find(before); at != std::string_view::npos; at = source.find(before, at + 1)) {
            const std::optional<unsigned> letter = fourDigits(source.substr(at + before.size()));
            if (letter && isIcon(*letter)) {
                icons.try_emplace(static_cast<wchar_t>(*letter), file);
            }
        }
    }
}

Letters iconsIn(const fs::path& folder) {
    Letters icons;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder)) {
        if (const fs::path kind = entry.path().extension(); kind == L".cpp" || kind == L".h") {
            std::ifstream file(entry.path(), std::ios::binary);
            const std::string source{std::istreambuf_iterator<char>(file), {}};
            addIconsOf(source, entry.path().filename().wstring(), icons);
        }
    }
    return icons;
}

void findsIconsHoweverTheyAreWritten() {
    Letters icons;
    addIconsOf("Glyph = 0xE711; L\"\\uE768\\uE769\" L\"&#xe74e;\" 0xE81123 0xFFFF 0xE7", L"a file", icons);
    std::wstring found;
    std::ranges::transform(icons, std::back_inserter(found), &Letters::value_type::first);
    CHECK(found == L"\xE711\xE74E\xE768\xE769");
}

class IconFont {
public:
    IconFont() {
        SelectObject(screen_.get(), font_.get());
        std::array<wchar_t, LF_FACESIZE> name{};
        GetTextFaceW(screen_.get(), LF_FACESIZE, name.data());
        CHECK(std::wstring_view(name.data()) == snip::look::font::Icons);  // Windows takes another one if it isn't there
    }

    [[nodiscard]] bool has(wchar_t letter) const {
        WORD place = 0;
        CHECK(GetGlyphIndicesW(screen_.get(), &letter, 1, &place, GGI_MARK_NONEXISTING_GLYPHS) == 1);
        return place != 0xFFFF;
    }

private:
    struct Release {
        void operator()(HDC screen) const noexcept { DeleteDC(screen); }
        void operator()(HFONT font) const noexcept { DeleteObject(font); }
    };
    std::unique_ptr<std::remove_pointer_t<HFONT>, Release> font_{
        CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    DEFAULT_QUALITY, DEFAULT_PITCH, snip::look::font::Icons)};
    std::unique_ptr<std::remove_pointer_t<HDC>, Release> screen_{CreateCompatibleDC(nullptr)};  // goes first, it holds the font
};

void hasEveryIcon(const fs::path& source) {
    const Letters icons = iconsIn(source);
    CHECK(icons.contains(L'\xE711') && icons.contains(L'\xE768') && icons.contains(L'\xE783'));  // one of each way
    const IconFont font;
    CHECK(!font.has(L'\xFFFE'));  // no font has this one
    for (const auto& [letter, file] : icons) {
        const bool isThere = font.has(letter);
        if (!isThere) {
            std::fwprintf(stderr, L"%ls: the icon font has no %04X\n", file.c_str(), static_cast<unsigned>(letter));
        }
        CHECK(isThere);
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        return 2;
    }
    findsIconsHoweverTheyAreWritten();
    hasEveryIcon(argv[1]);
    return snip::test::checkResult();
}
