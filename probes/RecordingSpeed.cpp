// Does the recorder keep up with a whole screen at 50 frames a second?
//
// Makes the pictures in memory and hands them over as the capture will, so it says nothing
// about the capture itself. Storing has 20 ms for each picture. If it takes longer, pictures
// have to make place for newer ones.
//
// With a number, such as "RecordingSpeed 6", it only records the two photos, with that many
// threads for the GIF. That tells how many are worth it.
//
// Shows nothing and reads nothing from the screen. For a minute it keeps the processor
// busy and uses more than a gigabyte in the folder for temporary files, which it empties again.

#include "Timing.h"

#include "core/Image.h"
#include "recorder/PictureStore.h"
#include "recorder/RecordingFiles.h"
#include "recorder/RecordingPipeline.h"
#include "recorder/gif/EncodingThreads.h"
#include "win/Handle.h"

#include <psapi.h>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <random>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

using probe::Samples;
using probe::ticks;
using probe::toMs;
using snip::Image;
using snip::recorder::Clip;
using snip::recorder::FileBlocks;
using snip::recorder::GifFile;
using snip::recorder::Hundredths;
using snip::recorder::PictureStore;
using snip::recorder::RecordingPipeline;
using snip::recorder::gif::EncodingThreads;

namespace {

constexpr std::uint32_t Width = 1920;
constexpr std::uint32_t Height = 1080;
constexpr int FrameCount = 250;  // 5 seconds
constexpr Hundredths Step{2};
constexpr double StepMs = 20;

struct Scene {
    std::string name;
    std::function<void(int frame, Image& into)> draw;
};

void setColor(Image& image, std::uint32_t x, std::uint32_t y, double red, double green, double blue) {
    const auto channel = [](double value) {
        return static_cast<std::byte>(static_cast<int>(std::clamp(value, 0.0, 255.0)));
    };
    const std::array pixel{channel(blue), channel(green), channel(red), std::byte{0xFF}};
    std::memcpy(&image.row(y)[x * Image::BytesPerPixel], pixel.data(), pixel.size());
}

// ---- A photo that moves, so that every tile of every frame is new ----

// A number from 0 to 1 that always belongs to the same place.
double noiseAt(std::uint32_t x, std::uint32_t y, std::uint32_t layer) {
    std::uint32_t mixed = x * 374761393U + y * 668265263U + layer * 2246822519U;
    mixed = (mixed ^ (mixed >> 13)) * 1274126177U;
    return (mixed ^ (mixed >> 16)) / 4294967295.0;
}

// The same with soft steps, for points that are `size` pixels apart.
double softNoise(std::uint32_t x, std::uint32_t y, std::uint32_t size, std::uint32_t layer) {
    const auto soften = [](double part) { return part * part * (3 - 2 * part); };
    const double right = soften(static_cast<double>(x % size) / size);
    const double down = soften(static_cast<double>(y % size) / size);
    const std::uint32_t column = x / size;
    const std::uint32_t row = y / size;
    const double above = std::lerp(noiseAt(column, row, layer), noiseAt(column + 1, row, layer), right);
    const double below =
        std::lerp(noiseAt(column, row + 1, layer), noiseAt(column + 1, row + 1, layer), right);
    return std::lerp(above, below, down);
}

// Both together never move by whole tiles, or the store would find tiles it already has.
constexpr std::uint32_t movedRight(int frame) { return static_cast<std::uint32_t>(frame) * 3; }
constexpr std::uint32_t movedDown(int frame) { return static_cast<std::uint32_t>(frame) * 7 / 10; }

// More grain is harder to pack.
Scene movingPhoto(const char* name, double strength) {
    Image photo(Width + movedRight(FrameCount), Height + movedDown(FrameCount));
    for (std::uint32_t y = 0; y < photo.height(); ++y) {
        for (std::uint32_t x = 0; x < photo.width(); ++x) {
            double light = 0;
            std::uint32_t layer = 0;
            for (std::uint32_t size = 256; size >= 8; size /= 2) {
                light += softNoise(x, y, size, layer++) * size / 504;
            }
            const double warmth = softNoise(x, y, 400, 10) * 0.4 + 0.6;
            const double grain = (noiseAt(x, y, 11) - 0.5) * strength;
            setColor(photo, x, y, 270 * light * warmth + grain, 240 * light + grain,
                     270 * light * (1.6 - warmth) + grain);
        }
    }
    return {name, [photo = std::move(photo)](int frame, Image& into) {
                for (std::uint32_t y = 0; y < Height; ++y) {
                    std::ranges::copy(photo.row(y + movedDown(frame))
                                          .subspan(movedRight(frame) * Image::BytesPerPixel, into.stride()),
                                      into.row(y).begin());
                }
            }};
}

// ---- A page of text where one line changes ----

class Page {
public:
    Page() : picture_(Width, Height) {
        std::ranges::fill(picture_.pixels(), std::byte{0xFF});
        for (std::uint32_t line = 0; line < Lines; ++line) {
            writeLine(line);
        }
    }

    void draw(int frame, Image& into) {
        writeLine(static_cast<std::uint32_t>(frame) % Lines);
        std::ranges::copy(picture_.pixels(), into.pixels().begin());
    }

private:
    static constexpr std::uint32_t LineHeight = 20;
    static constexpr std::uint32_t Lines = Height / LineHeight;
    static constexpr std::uint32_t LetterWidth = 8;

    // Marks as dense as letters, with the grays of their soft edges.
    void writeLine(std::uint32_t line) {
        constexpr std::array<double, 8> Inks = {255, 255, 255, 255, 32, 32, 128, 192};
        for (std::uint32_t y = line * LineHeight + 5; y < (line + 1) * LineHeight - 4; ++y) {
            for (std::uint32_t x = 40; x < Width - 40; ++x) {
                const bool betweenLetters = x % LetterWidth >= 6;
                const double ink = betweenLetters ? 255 : Inks[random_() % Inks.size()];
                setColor(picture_, x, y, ink, ink, ink);
            }
        }
    }

    Image picture_;
    std::mt19937 random_;
};

Scene changingPage() {
    return {"page", [page = Page()](int frame, Image& into) mutable { page.draw(frame, into); }};
}

// ---- Measuring ----

// A folder of its own for temporary files, gone at the end.
class WorkFolder {
public:
    WorkFolder()
        : path_(std::filesystem::temp_directory_path() /
                ("RecordingSpeed" + std::to_string(GetCurrentProcessId()))) {
        std::filesystem::create_directory(path_);
    }
    ~WorkFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    WorkFolder(const WorkFolder&) = delete;
    WorkFolder& operator=(const WorkFolder&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

// Waits for even points in time. An ordinary sleep can be 15 ms late.
class Pace {
public:
    Pace()
        : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS)) {
        if (!timer_) {
            snip::throwLastError("CreateWaitableTimerEx");
        }
    }
    // Returns how much later than asked it is.
    double waitUntil(double ms) const {
        if (const double left = ms - toMs(ticks() - start_); left > 0) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(left * 10000);
            SetWaitableTimer(timer_.get(), &due, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(timer_.get(), INFINITE);
        }
        return toMs(ticks() - start_) - ms;
    }

private:
    snip::Handle timer_;
    std::int64_t start_ = ticks();
};

// As in the app.
void workInTheBackground() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

void timeStoring(const Scene& scene, const std::filesystem::path& folder) {
    PictureStore store(Width, Height, std::make_unique<FileBlocks>(folder));
    Image picture(Width, Height);
    const std::string name = scene.name + ", store one picture";
    Samples storing(name.c_str());
    for (int frame = 0; frame < FrameCount; ++frame) {
        scene.draw(frame, picture);
        const std::int64_t start = ticks();
        (void)store.add(picture);
        storing.add(toMs(ticks() - start));
    }
    storing.print();
    const double packed = static_cast<double>(store.bytesUsed()) / FrameCount;
    std::printf("  %.0f KB a picture, %.0f%% of the raw size\n", packed / 1024,
                packed * 100 / static_cast<double>(picture.pixels().size()));
}

void timeRecording(const Scene& scene, const std::filesystem::path& folder, EncodingThreads& threads) {
    struct End {
        std::int64_t at;
        std::size_t frames;
    };
    std::promise<End> kept;
    std::promise<End> written;
    const auto finish = [](std::promise<End>& promise, std::size_t frames, const std::exception_ptr& failure) {
        if (failure) {
            promise.set_exception(failure);
        } else {
            promise.set_value({ticks(), frames});
        }
    };
    GifFile file(folder / (scene.name + ".gif"));
    RecordingPipeline pipeline(
        std::make_shared<PictureStore>(Width, Height, std::make_unique<FileBlocks>(folder)), true, file, threads,
        {.kept = [&](const Clip& clip, const std::exception_ptr& failure) {
             finish(kept, clip.frames.size(), failure);
         },
         .written = [&](const std::exception_ptr& failure) { finish(written, 0, failure); }},
        workInTheBackground);

    const std::string givingName = scene.name + ", hand over one picture";
    const std::string lateName = scene.name + ", picture made too late by";
    Samples giving(givingName.c_str());
    Samples late(lateName.c_str());
    const Pace pace;
    for (int frame = 0; frame < FrameCount; ++frame) {
        pace.waitUntil(frame * StepMs);
        Image picture = pipeline.spareImage();
        scene.draw(frame, picture);
        const std::int64_t start = ticks();
        pipeline.add({.picture = std::move(picture), .pointer = {}, .start = Step * frame});
        giving.add(toMs(ticks() - start));
        late.add(std::max(pace.waitUntil(frame * StepMs) - StepMs, 0.0));
    }
    pace.waitUntil(FrameCount * StepMs);
    const std::int64_t stopped = ticks();
    pipeline.stop(Step * FrameCount);

    const End keptEnd = kept.get_future().get();
    const End writtenEnd = written.get_future().get();
    giving.print();
    late.print();
    std::printf("  %zu of %d pictures replaced\n", static_cast<std::size_t>(FrameCount) - keptEnd.frames,
                FrameCount);
    std::printf("  all stored %.0f ms after stop, GIF ready %.0f ms after stop, %.1f MB\n",
                toMs(keptEnd.at - stopped), toMs(writtenEnd.at - stopped),
                static_cast<double>(file.size()) / 1024 / 1024);
}

double peakMemoryInMb() {
    PROCESS_MEMORY_COUNTERS memory{};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory);
    return static_cast<double>(memory.PeakPagefileUsage) / 1024 / 1024;
}

}  // namespace

int main(int count, char* arguments[]) {
    try {
        const WorkFolder folder;
        const std::size_t given = count > 1 ? std::strtoul(arguments[1], nullptr, 10) : 0;
        EncodingThreads threads(given ? given : EncodingThreads::countFor(std::thread::hardware_concurrency()),
                                workInTheBackground);
        std::printf("%u x %u, %d pictures, 50 a second, %zu threads for the GIF\n", Width, Height, FrameCount,
                    threads.count());
        std::vector<Scene> scenes{movingPhoto("smooth photo", 4), movingPhoto("grainy photo", 16)};
        if (!given) {
            scenes.push_back(changingPage());
        }
        const double before = peakMemoryInMb();
        for (const Scene& scene : scenes) {
            if (!given) {
                timeStoring(scene, folder.path());
            }
            timeRecording(scene, folder.path(), threads);
        }
        std::printf("memory at its highest %.0f MB, %.0f MB of it for the made-up pictures\n", peakMemoryInMb(),
                    before);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "stopped: %s\n", error.what());
        return 1;
    }
    return 0;
}
