// Reads made-up pictures with Windows' own text reader. A Windows without one is told, not failed.

#include "Check.h"
#include "reader/TextReader.h"
#include "ui/Sample.h"
#include "win/Com.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <string>

using namespace snip;

namespace {

Image written(ui::Size size, const std::vector<std::wstring>& lines, int fontSize, look::Color paper, look::Color ink) {
    ui::Fonts fonts;
    return ui::drawImage(size, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
        canvas.clear(paper);
        int top = 4;
        for (const std::wstring& line : lines) {
            canvas.words({4, top, size.width, size.height}, line, fontSize, ink);
            top += fontSize * 2;
        }
    });
}

void putsWordsTogether() {
    using reader::lineOf;
    CHECK(lineOf(std::array<std::wstring_view, 3>{L"Invoice", L"", L"2026"}) == L"Invoice 2026");
    const std::wstring first{wchar_t{0x6771}};
    const std::wstring second{wchar_t{0x4EAC}};
    CHECK(lineOf(std::array<std::wstring_view, 2>{first, second}) == first + second);
    CHECK(lineOf(std::array<std::wstring_view, 3>{first, second, L"2026"}) == first + second + L" 2026");
    CHECK(lineOf({}).empty());
}

void readsWhatIsWritten() {
    const look::Color white = look::rgb(0xFFFFFF);
    const look::Color black = look::rgb(0x000000);
    const auto start = std::chrono::steady_clock::now();
    const std::wstring found = reader::textIn(written({420, 90}, {L"Invoice number 48213", L"Please pay before Friday"}, 14, white, black));
    std::printf("read after %lld ms: \"%ls\"\n",
                static_cast<long long>((std::chrono::steady_clock::now() - start) / std::chrono::milliseconds(1)), found.c_str());
    CHECK(found == L"Invoice number 48213\r\nPlease pay before Friday");
    const std::wstring onDark = reader::textIn(written({260, 30}, {L"Build finished"}, 12, look::rgb(0x1E1E1E), look::rgb(0xD4D4D4)));
    std::printf("on dark: \"%ls\"\n", onDark.c_str());
    CHECK(onDark == L"Build finished");
    CHECK(reader::textIn(Image(300, 200)).empty() && reader::textIn(Image(1, 1)).empty() && reader::textIn(Image()).empty());
    CHECK(reader::textIn(written({4000, 60}, {L"A long line"}, 14, white, black)) == L"A long line");
}

}  // namespace

int main() {
    const ComHere com;
    putsWordsTogether();
    const auto start = std::chrono::steady_clock::now();
    const bool canRead = reader::canRead();
    std::printf("asking whether Windows can read took %.1f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    if (canRead) {
        readsWhatIsWritten();
    } else {
        std::puts("NOT TESTED: Windows has no text reader here for the person's languages");
        CHECK(reader::textIn(Image(10, 10)).empty());
    }
    return test::checkResult();
}
