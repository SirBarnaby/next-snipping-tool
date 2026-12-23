// What a pinned GIF costs: makes one of 3,000 frames at 1920 by 1080 in the folder for temporary
// files, reads it as a pin does, and deletes it again. Shows nothing.
//
//   PlayGif          someone types
//   PlayGif photo    300 frames in which everything moves, the most that a GIF can ask for

#include "Photo.h"
#include "Timing.h"

#include "core/Image.h"
#include "recorder/PlayingGif.h"
#include "recorder/RecordingFiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"
#include "recorder/gif/GifFrames.h"

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

using namespace snip::recorder;
using probe::privateMb;
using probe::Samples;
using probe::ticks;
using probe::toMs;
using snip::Image;

namespace {

constexpr std::uint32_t Width = 1920;
constexpr std::uint32_t Height = 1080;

void fill(Image& image, std::uint32_t left, std::uint32_t top, std::uint32_t width, std::uint32_t height, std::uint32_t color) {
    for (std::uint32_t y = top; y < top + height; ++y) {
        auto* const row = reinterpret_cast<std::uint32_t*>(image.row(y).data());
        std::fill(row + left, row + left + width, 0xFF000000 | color);
    }
}

void makeTyping(const std::filesystem::path& path) {
    gif::EncodingThreads threads(4);
    GifFile file(path);
    gif::GifEncoder encoder(Width, Height, file, threads);
    Image screen(Width, Height);
    fill(screen, 0, 0, Width, Height, 0x2D6BA0);
    fill(screen, 200, 100, 1500, 800, 0xFFFFFF);
    constexpr int Frames = 3000;
    for (int i = 0; i < Frames; ++i) {
        const auto letter = static_cast<std::uint32_t>(i % 3600);
        fill(screen, 220 + letter % 120 * 12, 140 + letter / 120 * 24, 9, 14, 0x303030);
        encoder.add(screen, Hundredths(i * 5));
    }
    encoder.finish(Hundredths(Frames * 5));
}

void makePhoto(const std::filesystem::path& path) {
    gif::EncodingThreads threads(4);
    GifFile file(path);
    gif::GifEncoder encoder(Width, Height, file, threads);
    constexpr int Frames = 300;
    constexpr std::uint32_t Step = 4;
    const Image photo = probe::madeUpPhoto(Width + Frames * Step, Height, 4);
    Image screen(Width, Height);
    for (int i = 0; i < Frames; ++i) {
        for (std::uint32_t y = 0; y < Height; ++y) {
            const auto from = photo.row(y).subspan(static_cast<std::size_t>(i) * Step * Image::BytesPerPixel, screen.stride());
            std::ranges::copy(from, screen.row(y).begin());
        }
        encoder.add(screen, Hundredths(i * 5));
    }
    encoder.finish(Hundredths(Frames * 5));
}

void measure(const std::filesystem::path& path) {
    std::printf("%.1f MB on the disk\n", static_cast<double>(std::filesystem::file_size(path)) / 1e6);
    const double before = privateMb();
    auto start = ticks();
    gif::GifFrames frames(path);
    std::printf("opened %zu frames in %.0f ms\n", frames.delays().size(), toMs(ticks() - start));
    Samples each("read a frame");
    for (std::size_t frame = 0; frame < frames.delays().size(); ++frame) {
        start = ticks();
        (void)frames.picture(frame);
        each.add(toMs(ticks() - start));
    }
    each.print();
    std::printf("memory for it: %.1f MB\n", privateMb() - before);
}

void play(const std::filesystem::path& path) {
    const double before = privateMb();
    std::atomic<int> shown = 0;
    const PlayingGif playing(path, [&](const std::shared_ptr<const Image>&) { ++shown; });
    FILETIME unused;
    FILETIME kernelBefore;
    FILETIME userBefore;
    FILETIME kernelAfter;
    FILETIME userAfter;
    Sleep(1000);
    const int shownBefore = shown;
    GetProcessTimes(GetCurrentProcess(), &unused, &unused, &kernelBefore, &userBefore);
    Sleep(10'000);
    GetProcessTimes(GetCurrentProcess(), &unused, &unused, &kernelAfter, &userAfter);
    const auto ms = [](const FILETIME& from, const FILETIME& to) {
        return static_cast<double>(((static_cast<std::uint64_t>(to.dwHighDateTime) << 32 | to.dwLowDateTime) -
                                    (static_cast<std::uint64_t>(from.dwHighDateTime) << 32 | from.dwLowDateTime))) / 1e4;
    };
    std::printf("played %d frames in 10 s, with %.1f %% of one core and %.1f MB\n", shown - shownBefore,
                (ms(kernelBefore, kernelAfter) + ms(userBefore, userAfter)) / 100, privateMb() - before);
}

}  // namespace

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 1;
    }
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("PlayGif" + std::to_string(GetCurrentProcessId()) + ".gif");
    int result = 0;
    try {
        argc > 1 && std::string_view(argv[1]) == "photo" ? makePhoto(path) : makeTyping(path);
        measure(path);
        play(path);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        result = 1;
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    CoUninitialize();
    return result;
}
