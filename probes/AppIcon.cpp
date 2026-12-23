// Draws the app's icon and writes it as an .ico file, in the sizes that Windows asks for at 100
// to 300% scaling.
//
//   AppIcon <file>

#include "files/Png.h"
#include "ui/Sample.h"

#include <objbase.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace snip;
using namespace snip::ui;

namespace {

// A blue tile, as Windows 10's own apps have, with the frame and the pointer of a snip. All in
// whole pixels, so that it stays sharp when it is small.
Image draw(int size, Fonts& fonts) {
    constexpr look::Color Tile = look::rgb(0x0078D7);
    constexpr look::Color White = look::rgb(0xFFFFFF);
    return drawImage({size, size}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget&) {
        canvas.fill({0, 0, size, size}, Tile);
        const int line = std::max(1, (size + 8) / 16);
        const int edge = size * 3 / 16;
        const int end = size * 11 / 16;
        const int arm = std::max(2, (end - edge) * 3 / 8);
        // The corners of the frame, without the one that is being drawn
        canvas.fill({edge, edge, edge + arm, edge + line}, White);
        canvas.fill({edge, edge, edge + line, edge + arm}, White);
        canvas.fill({end - arm, edge, end, edge + line}, White);
        canvas.fill({end - line, edge, end, edge + arm}, White);
        canvas.fill({edge, end - line, edge + arm, end}, White);
        canvas.fill({edge, end - arm, edge + line, end}, White);
        // The cross pointer there
        const int middle = end - line;
        const int reach = std::max(2, size * 3 / 16);
        canvas.fill({middle - reach, middle, middle + line + reach, middle + line}, White);
        canvas.fill({middle, middle - reach, middle + line, middle + line + reach}, White);
    });
}

void add(std::vector<std::byte>& bytes, std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
        bytes.push_back(static_cast<std::byte>(value >> (8 * i) & 0xFF));
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fputs("AppIcon <file>\n", stderr);
        return 2;
    }
    try {
        require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx");
        constexpr std::array Sizes = {16, 20, 24, 32, 40, 48, 64, 96, 256};
        Fonts fonts;
        std::vector<std::byte> head;
        std::vector<std::byte> pictures;
        add(head, 0, 2);
        add(head, 1, 2);  // an icon
        add(head, static_cast<std::uint32_t>(Sizes.size()), 2);
        const std::size_t start = 6 + 16 * Sizes.size();
        for (const int size : Sizes) {
            const auto png = files::toPng(draw(size, fonts));
            add(head, static_cast<std::uint32_t>(size % 256), 1);  // 0 stands for 256
            add(head, static_cast<std::uint32_t>(size % 256), 1);
            add(head, 0, 2);
            add(head, 1, 2);
            add(head, 32, 2);
            add(head, static_cast<std::uint32_t>(png.size()), 4);
            add(head, static_cast<std::uint32_t>(start + pictures.size()), 4);
            pictures.insert(pictures.end(), png.begin(), png.end());
        }
        std::ofstream file(argv[1], std::ios::binary);
        file.write(reinterpret_cast<const char*>(head.data()), static_cast<std::streamsize>(head.size()));
        file.write(reinterpret_cast<const char*>(pictures.data()), static_cast<std::streamsize>(pictures.size()));
        return file ? 0 : 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
