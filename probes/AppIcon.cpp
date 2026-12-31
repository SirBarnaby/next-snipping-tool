// Draws the app's icon and writes it as an .ico file, in the sizes that Windows asks for at 100
// to 300% scaling.
//
//   AppIcon <file>

#include "files/Png.h"
#include "ui/Paint.h"
#include "ui/Sample.h"

#include <objbase.h>

#include <array>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace snip;
using namespace snip::ui;

namespace {

Image draw(int size, Fonts& fonts) {
    return drawImage({size, size}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget&) { paintAppIcon(canvas, {0, 0, size, size}); });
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
