// What does a recording cost while it runs?
//
//   RecordingCost                      every clip, at 1920 by 1080 and at 3840 by 2160
//   RecordingCost <seconds>            the same with recordings of this length instead of 6 seconds
//   RecordingCost <seconds> <words>    only the clips whose first line has these words, such as "types, 3840"
//
// The screen is made up, but its pictures are on the graphics chip and come as the capture hands them
// over, 50 a second. Everything behind that is the recorder as in the app, with its files. So the
// numbers are those of a real recording, on any PC and also for a screen that nobody has.
//
// Shows nothing and reads nothing from the screen. Its files are in the folder for temporary ones and
// go at the end.

#include "Pace.h"
#include "Photo.h"
#include "Timing.h"

#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "recorder/RecordingSession.h"
#include "win/Clock.h"

#include <windows.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::recorder;
using snip::ComPtr;
using snip::Image;
using snip::Rect;
using snip::Time;
using snip::capture::ScreenPicture;
using snip::graphics::Device;

namespace {

constexpr int FramesPerSecond = 50;

struct Size {
    int width;
    int height;
    [[nodiscard]] Rect whole() const { return {0, 0, width, height}; }
};

// ---- What there is to see. All of it lies on the graphics chip before anything is measured ----

ComPtr<ID3D11Texture2D> toChip(const Device& device, const Image& image) {
    auto texture = snip::graphics::makeTexture(device, image.width(), image.height(), false);
    device.context->UpdateSubresource(texture.Get(), 0, nullptr, image.pixels().data(), static_cast<UINT>(image.stride()), 0);
    return texture;
}

void copyPart(const Device& device, ID3D11Texture2D* from, int left, int top, ID3D11Texture2D* into, const Rect& where) {
    const D3D11_BOX box{static_cast<UINT>(left), static_cast<UINT>(top), 0,
                        static_cast<UINT>(left + where.width()), static_cast<UINT>(top + where.height()), 1};
    device.context->CopySubresourceRegion(into, 0, static_cast<UINT>(where.left), static_cast<UINT>(where.top), 0, from, 0, &box);
}

constexpr int LineHeight = 20;

// Marks as dense as letters, with the grays of their soft edges.
Image pageOfText(int width, int height, std::uint32_t seed) {
    constexpr std::array<int, 8> Inks = {255, 255, 255, 255, 32, 32, 128, 192};
    std::mt19937 random(seed);
    Image page(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    for (std::uint32_t y = 0; y < page.height(); ++y) {
        auto* const row = reinterpret_cast<std::uint32_t*>(page.row(y).data());
        const bool isBetweenLines = y % LineHeight < 5 || y % LineHeight > LineHeight - 5;
        for (std::uint32_t x = 0; x < page.width(); ++x) {
            const auto ink = static_cast<std::uint32_t>(isBetweenLines || x % 8 >= 6 ? 255 : Inks[random() % Inks.size()]);
            row[x] = 0xFF000000 | ink << 16 | ink << 8 | ink;
        }
    }
    return page;
}

struct Scene {
    ComPtr<ID3D11Texture2D> first;
    // Changes the picture before into this one, and says where. Nothing if only the pointer moves.
    std::function<Rect(int frame, ID3D11Texture2D* into)> change;
};

Scene movingPointer(const Device& device, Size size) {
    return {toChip(device, pageOfText(size.width, size.height, 1)), [](int, ID3D11Texture2D*) { return Rect{}; }};
}

Scene typing(const Device& device, Size size) {
    const auto other = toChip(device, pageOfText(size.width, size.height, 2));
    return {toChip(device, pageOfText(size.width, size.height, 1)), [=](int frame, ID3D11Texture2D* into) {
                // A letter at a time, each in its place in the line.
                const int left = 40 + frame * 8 % (size.width - 80);
                const Rect where{left, 400, left + 8, 400 + LineHeight};
                copyPart(device, other.Get(), where.left, where.top, into, where);
                return where;
            }};
}

Scene scrolling(const Device& device, Size size) {
    const Rect window{size.width / 4, size.height / 8, size.width * 3 / 4, size.height * 7 / 8};
    constexpr int Most = 4000;
    const auto page = toChip(device, pageOfText(window.width(), window.height() + Most, 3));
    return {toChip(device, pageOfText(size.width, size.height, 1)), [=](int frame, ID3D11Texture2D* into) {
                copyPart(device, page.Get(), 0, frame * 7 % Most, into, window);
                return window;
            }};
}

Scene movingPhoto(const Device& device, Size size) {
    constexpr int Most = 900;
    const auto photo = toChip(device, probe::madeUpPhoto(static_cast<std::uint32_t>(size.width + Most), static_cast<std::uint32_t>(size.height + Most / 4), 10));
    return {toChip(device, pageOfText(size.width, size.height, 1)), [=](int frame, ID3D11Texture2D* into) {
                // Never by whole tiles, or the store would find some that it has.
                copyPart(device, photo.Get(), frame * 3 % Most, frame * 3 % Most / 4, into, size.whole());
                return size.whole();
            }};
}

// ---- The screen ----

class MadeUpScreen {
public:
    MadeUpScreen(Device device, Size size, Scene scene) : device_(std::move(device)), size_(size), scene_(std::move(scene)) {}

    ScreenSource source() {
        return {.screen = {.name = L"made up", .area = size_.whole(), .redraw = 13ms, .turn = {}, .adapter = {}, .output = {}},
                .follow = [this](snip::capture::Follower& follower) -> std::shared_ptr<void> {
                    return std::make_shared<std::jthread>([this, &follower](const std::stop_token& stop) { run(follower, stop); });
                },
                .read = [reader = std::make_shared<snip::capture::PictureReader>(device_)](
                            const ScreenPicture& picture, const Rect& part, Patch& tiles) { readTiles(*reader, picture, part, tiles); },
                .isLocked = [] { return false; },
                .isThere = [] { return true; }};
    }
    [[nodiscard]] int frames() const noexcept { return frames_; }

private:
    void run(snip::capture::Follower& follower, const std::stop_token& stop) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);  // as the capture
        const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
            .kind = snip::capture::PointerShape::Kind::Color, .width = 16, .height = 16, .stride = 64, .hotspot = {},
            .bytes = std::vector<std::byte>(std::size_t{16} * 64, std::byte{0xFF})});
        const probe::Pace pace;
        std::shared_ptr<ScreenPicture> latest;
        frames_ = 0;
        for (int frame = 0; !stop.stop_requested(); ++frame) {
            (void)pace.waitUntil(frame * 1000.0 / FramesPerSecond);
            Rect changed = size_.whole();
            if (const bool isFirst = !latest; isFirst || scene_.change) {
                auto next = freePicture();
                device_.context->CopyResource(next->texture.Get(), isFirst ? scene_.first.Get() : latest->texture.Get());
                if (!isFirst) {
                    changed = scene_.change(frame, next->texture.Get());
                }
                if (isFirst || !changed.empty()) {
                    latest = std::move(next);
                    latest->appeared = snip::now();
                }
            }
            const snip::capture::Pointer pointer{.shape = shape, .corner = {200 + frame * 5 % 800, 300}, .visible = true};
            const std::span<const Rect> where(&changed, changed.empty() ? 0 : 1);
            follower.take({.picture = latest, .pictureChanged = !changed.empty(), .changed = where, .pointer = pointer});
            ++frames_;
        }
    }
    std::shared_ptr<ScreenPicture> freePicture() {
        const auto free = std::ranges::find_if(pictures_, [](const auto& each) { return each.use_count() == 1; });
        if (free != pictures_.end()) {
            return *free;
        }
        auto picture = std::make_shared<ScreenPicture>();
        picture->texture = snip::graphics::makeTexture(device_, static_cast<UINT>(size_.width), static_cast<UINT>(size_.height), false);
        picture->screen = size_.whole();
        pictures_.push_back(picture);
        return picture;
    }

    Device device_;
    Size size_;
    Scene scene_;
    std::vector<std::shared_ptr<ScreenPicture>> pictures_;
    std::atomic<int> frames_ = 0;
};

// Whoever only looks costs what the screen itself does.
class Onlooker final : public snip::capture::Follower {
public:
    void take(const snip::capture::Frame&) noexcept override {}
    void lost(snip::capture::Loss) noexcept override {}
};

// ---- Measuring ----

// Of all threads and cores together.
double processorMs() {
    FILETIME made{};
    FILETIME ended{};
    FILETIME kernel{};
    FILETIME user{};
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    const auto asMs = [](const FILETIME& time) {
        return static_cast<double>(static_cast<std::uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime) / 10'000;
    };
    return asMs(kernel) + asMs(user);
}

void handleMessagesFor(Time longest, const std::function<bool()>& isDone = [] { return false; }) {
    const Time end = snip::now() + longest;
    while (!isDone() && snip::now() < end) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
}

double ms(Time time) { return std::chrono::duration<double, std::milli>(time).count(); }

void measure(const Device& device, Size size, Scene scene, const std::filesystem::path& folder, Time length) {
    MadeUpScreen screen(device, size, std::move(scene));
    const ScreenSource source = screen.source();
    double alone = 0;  // for a frame
    {
        Onlooker onlooker;
        const auto following = source.follow(onlooker);
        std::this_thread::sleep_for(500ms);  // the first pictures get their memory
        const double before = processorMs();
        const int framesBefore = screen.frames();
        std::this_thread::sleep_for(2s);
        alone = (processorMs() - before) / std::max(screen.frames() - framesBefore, 1);
    }

    bool isWritten = false;
    std::optional<Clip> clip;
    std::string failure;
    const auto note = [&](const std::exception_ptr& what) {
        try {
            if (what) {
                std::rethrow_exception(what);
            }
        } catch (const std::exception& error) {
            failure = error.what();
        }
    };
    const double memoryBefore = probe::privateMb();
    RecordingSession session(source, {.area = size.whole(), .step = Hundredths{100 / FramesPerSecond}, .folder = folder},
                             {.ended = [&](RecordingEnd) { failure = "it ended by itself"; },
                              .kept =
                                  [&](Clip kept, const std::exception_ptr& what) {
                                      note(what);
                                      clip = std::move(kept);
                                  },
                              .written =
                                  [&](const std::exception_ptr& what) {
                                      note(what);
                                      isWritten = true;
                                  }});
    const Time start = snip::now();
    const double processorBefore = processorMs();
    double memory = 0;
    while (snip::now() - start < length) {
        handleMessagesFor(100ms);
        memory = std::max(memory, probe::privateMb() - memoryBefore);
    }
    const double processor = processorMs() - processorBefore;
    const int frames = std::max(screen.frames(), 1);
    const Recorder::Effort effort = session.effort();
    const Time stopped = snip::now();
    session.stop(stopped);
    handleMessagesFor(120s, [&] { return isWritten && clip.has_value(); });
    const Time finished = snip::now();
    if (!failure.empty() || !isWritten || !clip) {
        std::printf("  it failed: %s\n", failure.empty() ? "it wasn't ready in two minutes" : failure.c_str());
        return;
    }
    const double each = processor / frames - alone;
    std::printf("  processor    %.1f ms for each frame, %.0f%% of one core\n", each, each * FramesPerSecond / 10);
    if (effort.read > 0) {
        std::printf("  reading      %.1f ms on average, %.1f ms at most, for %d pictures\n", ms(effort.reading) / effort.read, ms(effort.longestRead), effort.read);
    }
    std::printf("  left out     %d of %d\n", effort.leftOut, frames);
    std::printf("  GIF          %zu frames, %.1f MB, ready %.0f ms after Stop\n", clip->frames.size(), static_cast<double>(session.bytes()) / 1024 / 1024, ms(finished - stopped));
    std::printf("  memory       %.0f MB more at its highest, and %.0f MB of pictures in a file\n", memory, static_cast<double>(clip->store->bytesUsed()) / 1024 / 1024);
    std::fflush(stdout);
}

}  // namespace

int main(int count, char** arguments) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    const std::string wanted = count > 2 ? arguments[2] : "";
    const auto seconds = count > 1 ? std::strtoul(arguments[1], nullptr, 10) : 6UL;
    const auto folder = std::filesystem::temp_directory_path() / ("RecordingCost" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    int result = 0;
    try {
        const Device device = snip::graphics::createDevice();
        for (const Size size : {Size{1920, 1080}, Size{3840, 2160}}) {
            for (const auto& [name, make] : {std::pair("only the pointer moves", movingPointer), std::pair("someone types", typing),
                                             std::pair("a page scrolls in a window", scrolling),
                                             std::pair("a photo moves over the whole screen", movingPhoto)}) {
                const std::string first = std::string(name) + ", " + std::to_string(size.width) + " x " + std::to_string(size.height);
                if (first.find(wanted) != std::string::npos) {
                    std::puts(first.c_str());
                    measure(device, size, make(device, size), folder, std::chrono::seconds(seconds));
                }
            }
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "stopped: %s\n", error.what());
        result = 1;
    }
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    return result;
}
