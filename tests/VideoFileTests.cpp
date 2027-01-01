// A clip as an MP4, written by Windows' own encoder and read again with Windows' own decoder.

#include "Check.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "VideoPixels.h"
#include "recorder/KnownFailure.h"
#include "recorder/video/VideoFile.h"
#include "recorder/video/VideoPicture.h"
#include "win/Com.h"
#include "win/Handle.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>
#include <vector>

using namespace snip;
using namespace snip::recorder;
using namespace snip::recorder::video;
using namespace snip::test;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

struct PlayedFrame {
    Time start{0};
    Time length{0};
    std::vector<std::byte> picture;  // as NV12, without what the encoder has added at its edges
};

struct Played {
    Extent size;
    std::vector<PlayedFrame> frames;
};

// The decoder's pictures are as large as it likes them.
std::vector<std::byte> cut(const std::byte* from, DWORD bytes, std::size_t stride, Extent size) {
    const std::size_t rows = bytes * 2 / 3 / stride;
    std::vector<std::byte> picture(bytesOf(size));
    for (std::size_t y = 0; y < std::size_t{size.height} * 3 / 2; ++y) {
        const std::size_t row = y < size.height ? y : rows + (y - size.height);
        std::memcpy(picture.data() + y * size.width, from + row * stride, size.width);
    }
    return picture;
}

Played play(const fs::path& file) {
    Played played;
    ComPtr<IMFSourceReader> reader;
    require(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &reader), "opening the video");
    constexpr auto Stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    ComPtr<IMFMediaType> wanted;
    require(MFCreateMediaType(&wanted), "MFCreateMediaType");
    require(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "the kind");
    require(wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12), "the pictures");
    ComPtr<IMFMediaType> native;
    require(reader->GetNativeMediaType(Stream, 0, &native), "GetNativeMediaType");
    require(MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &played.size.width, &played.size.height), "the size");
    std::printf("%u x %u, matrix %u, range %u\n", played.size.width, played.size.height, MFGetAttributeUINT32(native.Get(), MF_MT_YUV_MATRIX, 0),
                MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_NOMINAL_RANGE, 0));
    require(reader->SetCurrentMediaType(Stream, nullptr, wanted.Get()), "SetCurrentMediaType");
    for (;;) {
        DWORD flags = 0;
        LONGLONG start = 0;
        ComPtr<IMFSample> sample;
        require(reader->ReadSample(Stream, 0, nullptr, &flags, &start, &sample), "ReadSample");
        if (sample) {
            LONGLONG length = 0;
            require(sample->GetSampleDuration(&length), "GetSampleDuration");
            ComPtr<IMFMediaType> type;
            require(reader->GetCurrentMediaType(Stream, &type), "GetCurrentMediaType");
            const UINT32 stride = MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, played.size.width);
            ComPtr<IMFMediaBuffer> buffer;
            require(sample->ConvertToContiguousBuffer(&buffer), "ConvertToContiguousBuffer");
            BYTE* bytes = nullptr;
            DWORD count = 0;
            require(buffer->Lock(&bytes, nullptr, &count), "Lock");
            played.frames.push_back({.start = Time(start), .length = Time(length),
                                     .picture = cut(reinterpret_cast<const std::byte*>(bytes), count, stride, played.size)});
            require(buffer->Unlock(), "Unlock");
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            return played;
        }
    }
}

Clip clipOf(const std::vector<Image>& pictures, const std::vector<int>& delays) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(pictures[0].width(), pictures[0].height());
    for (std::size_t i = 0; i < pictures.size(); ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(patchOf(pictures[i]))), .pointer = {}, .delay = Hundredths(delays[i])});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = pictures[0].width(), .bottom = pictures[0].height()};
    return clip;
}

bool isClose(Time a, Time b) { return std::chrono::abs(a - b) <= 1ms; }

// Each frame shows when it should, and for as long, and looks as it did.
void playsAsRecorded(const fs::path& folder) {
    const std::vector<Rgb> colors{0xFF0000, 0x0078D7, 0xFFFFFF, 0x000000, 0xFFB900, 0x107C10};
    std::vector<Image> pictures;
    for (const Rgb color : colors) {
        pictures.push_back(plain(321, 181, color));
    }
    const Clip clip = clipOf(pictures, {5, 3, 250, 10, 7, 100});
    const fs::path file = folder / L"colors.mp4";
    saveVideo(clip, file);
    const Played played = play(file);
    const std::vector<VideoFrame> wanted = videoFrames(clip);
    CHECK((played.size == Extent{322, 182}) && played.frames.size() == wanted.size());
    for (std::size_t i = 0; i < std::min(wanted.size(), played.frames.size()); ++i) {
        const PlayedFrame& frame = played.frames[i];
        const std::uint32_t middle = playedAt(frame.picture, played.size, 160, 90);
        const std::uint32_t corner = playedAt(frame.picture, played.size, 321, 181);
        const Rgb color = colors[wanted[i].frame];
        if (!isClose(frame.start, wanted[i].start) || !isClose(frame.length, wanted[i].length) || farthest(middle, color) > 6 || farthest(corner, color) > 6) {
            std::fprintf(stderr, "frame %zu: from %lld for %lld, and not from %lld for %lld. Its color is %06X and %06X, and not %06X\n", i,
                         static_cast<long long>(frame.start.count()), static_cast<long long>(frame.length.count()),
                         static_cast<long long>(wanted[i].start.count()), static_cast<long long>(wanted[i].length.count()), middle, corner, color);
            CHECK(false);
        }
    }
}

// Lines of one pixel, as small words have them, while something moves over them.
Image page(std::uint32_t width, std::uint32_t height, std::uint32_t moved) {
    return paint(width, height, [=](std::uint32_t x, std::uint32_t y) -> Rgb {
        if (x - moved < 60 && y - 40 < 40) {
            return 0x0078D7;
        }
        return y % 20 < 11 && (x * 7 + y / 20 * 3) % 5 < 2 ? 0x202020 : 0xFFFFFF;
    });
}

void keepsSmallWords(const fs::path& folder) {
    std::vector<Image> pictures;
    for (std::uint32_t i = 0; i < 20; ++i) {
        pictures.push_back(page(1280, 720, 10 * i));
    }
    const Clip clip = clipOf(pictures, std::vector<int>(pictures.size(), 4));
    const fs::path file = folder / L"words.mp4";
    const auto before = std::chrono::steady_clock::now();
    saveVideo(clip, file);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - before);
    const Played played = play(file);
    CHECK(played.frames.size() == pictures.size());
    double most = 0;
    for (std::size_t i = 0; i < played.frames.size(); ++i) {
        std::vector<std::byte> wanted(bytesOf(played.size));
        toNv12(pictures[i], played.size, wanted);
        std::uint64_t away = 0;
        const std::size_t lights = std::size_t{played.size.width} * played.size.height;
        for (std::size_t at = 0; at < lights; ++at) {
            away += static_cast<std::uint64_t>(std::abs(std::to_integer<int>(wanted[at]) - std::to_integer<int>(played.frames[i].picture[at])));
        }
        most = std::max(most, static_cast<double>(away) / static_cast<double>(lights));
    }
    std::printf("20 pictures of 1280 x 720 took %lld ms and %llu bytes. A pixel is %.2f of 255 away at most, on average\n", static_cast<long long>(took.count()),
                static_cast<unsigned long long>(fs::file_size(file)), most);
    CHECK(most < 4);
}

// As in the GIF. Any other choice of colors is there to make a GIF small, and a video has all of them.
void keepsBlackAndWhite(const fs::path& folder) {
    Clip clip = clipOf({plain(200, 100, 0x808080), plain(200, 100, 0xFF0000)}, {10, 10});
    clip.view.colors.mode = ColorMode::Monochrome;
    clip.view.colors.dithering = Dithering::None;
    saveVideo(clip, folder / L"black and white.mp4");
    for (const PlayedFrame& frame : play(folder / L"black and white.mp4").frames) {
        const std::uint32_t color = playedAt(frame.picture, {200, 100}, 100, 50);
        CHECK(farthest(color, 0x000000) <= 6 || farthest(color, 0xFFFFFF) <= 6);
    }
    clip.view.colors = {.mode = ColorMode::Fixed, .most = 2, .dithering = Dithering::None};
    saveVideo(clip, folder / L"all colors.mp4");
    CHECK(farthest(playedAt(play(folder / L"all colors.mp4").frames[0].picture, {200, 100}, 100, 50), 0x808080) <= 4);
}

std::size_t filesIn(const fs::path& folder) {
    return static_cast<std::size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
}

// It takes the place of a file that is there, and if that can't be, the file stays.
void isThereWholeOrNotAtAll(const fs::path& parent) {
    const fs::path folder = parent / L"alone";
    fs::create_directory(folder);
    const Clip clip = clipOf({plain(64, 64, 0xFF0000), plain(64, 64, 0x00FF00)}, {10, 10});
    const auto failureOf = [&](const fs::path& file) {
        std::exception_ptr failure;
        try {
            saveVideo(clip, file);
        } catch (const std::system_error&) {
            failure = std::current_exception();
        }
        CHECK(failure != nullptr);
        return knownFailure(failure);
    };
    CHECK(!failureOf(folder / L"not there" / L"a.mp4") && filesIn(folder) == 0);
    const fs::path mine = folder / L"mine.mp4";
    std::ofstream(mine) << "mine";
    {
        const Handle open(CreateFileW(mine.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));  // as a player has it
        CHECK(failureOf(mine) == SaveFailure::FileInUse && fs::file_size(mine) == 4 && filesIn(folder) == 1);
    }
    saveVideo(clip, mine);
    CHECK(play(mine).frames.size() == 2 && filesIn(folder) == 1);
}

}  // namespace

int main() {
    const ComHere com;
    const OwnFolder folder;
    if (!canWriteVideos()) {
        std::printf("this Windows has no parts for videos\n");
        return 0;
    }
    require(MFStartup(MF_VERSION, MFSTARTUP_LITE), "MFStartup");
    playsAsRecorded(folder.path());
    keepsSmallWords(folder.path());
    keepsBlackAndWhite(folder.path());
    isThereWholeOrNotAtAll(folder.path());
    MFShutdown();
    return checkResult();
}
