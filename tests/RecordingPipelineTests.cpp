#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/ClipWriter.h"
#include "recorder/FrameRenderer.h"
#include "recorder/RecordingPipeline.h"

#include <algorithm>
#include <numeric>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::Image;
using snip::recorder::BlockSource;
using snip::recorder::CapturedFrame;
using snip::recorder::Clip;
using snip::recorder::FrameRenderer;
using snip::recorder::HeapBlocks;
using snip::recorder::PictureStore;
using snip::recorder::RecordingPipeline;
using snip::recorder::gif::EncodingThreads;
using snip::recorder::gif::GifSink;

namespace {

constexpr std::uint32_t Width = 160;
constexpr std::uint32_t Height = 120;

struct Result {
    Clip clip;
    std::exception_ptr keepingFailed;
    std::exception_ptr writingFailed;
};

// Everything a recording needs, and a wait for its end.
struct Recorder {
    explicit Recorder(GifSink& sink, std::unique_ptr<BlockSource> blocks = std::make_unique<HeapBlocks>(),
                      std::size_t threadCount = 2)
        : threads(threadCount),
          pipeline(std::make_shared<PictureStore>(Width, Height, std::move(blocks)), true, sink, threads,
                   {.kept = [this](Clip clip, std::exception_ptr failure) {
                        result.clip = std::move(clip);
                        result.keepingFailed = std::move(failure);
                        kept.set_value();
                    },
                    .written = [this](std::exception_ptr failure) {
                        result.writingFailed = std::move(failure);
                        written.set_value();
                    }}) {}

    void add(CapturedFrame frame) {
        while (!pipeline.hasRoom()) {
            std::this_thread::sleep_for(1ms);
        }
        pipeline.add(std::move(frame));
    }
    void addPicture(const Image& image, int start) {
        add({.changed = patchOf(image), .pointer = {}, .start = Hundredths{start}});
    }
    Result stop(int length) {
        pipeline.stop(Hundredths{length});
        kept.get_future().wait();
        written.get_future().wait();
        return std::move(result);
    }

    Result result;
    std::promise<void> kept;
    std::promise<void> written;
    EncodingThreads threads;
    RecordingPipeline pipeline;
};

Image squareAt(std::uint32_t left) {
    return paint(Width, Height, [left](std::uint32_t x, std::uint32_t y) -> Rgb {
        return x >= left && x < left + 20 && y >= 30 && y < 50 ? 0x0078D7 : 0xF3F3F3;
    });
}

// The GIF must be whole and show the frames of the clip, with their delays.
void checkFile(const std::vector<std::byte>& file, const Clip& clip) {
    const Gif gif = readGif(file);
    const std::vector<std::size_t> order = clip.playOrder();
    CHECK(gif.frames.size() == order.size());
    FrameRenderer renderer(clip);
    for (std::size_t i = 0; i < std::min(order.size(), gif.frames.size()); ++i) {
        CHECK(sameColors(gif.frames[i].picture, renderer.render(clip.frames[order[i]])));
        CHECK(Hundredths{gif.frames[i].delay} == clip.frames[order[i]].delay);
    }
}

void writesWhatWasCaptured() {
    MemorySink sink;
    Recorder recorder(sink);
    const auto arrow = whiteSquare(3);
    int start = 0;
    for (std::uint32_t i = 0; i < 40; ++i) {
        CapturedFrame frame{.changed = {}, .pointer = {.shape = arrow}, .start = Hundredths{start}};
        frame.pointer.left = static_cast<int>(i) * 2;
        frame.pointer.top = 35;
        if (i % 3 == 0) {
            frame.changed = patchOf(squareAt(i * 3));
        }
        recorder.add(std::move(frame));
        start += 2 + static_cast<int>(i % 4);
    }
    const Result result = recorder.stop(start + 7);
    CHECK(!result.keepingFailed && !result.writingFailed && !recorder.pipeline.hasFailed());
    CHECK(result.clip.frames.size() == 40);
    CHECK(result.clip.length() == Hundredths{start + 7});
    CHECK(result.clip.frames[1].picture == result.clip.frames[0].picture);
    checkFile(sink.file, result.clip);
    const std::vector<std::uint64_t> bytes = recorder.pipeline.frameBytes();
    CHECK(bytes.size() == 40 && std::ranges::all_of(bytes, [&](std::uint64_t each) { return each > 0 && each < sink.file.size(); }));
    CHECK(std::accumulate(bytes.begin(), bytes.end(), std::uint64_t{0}) < sink.file.size());
}

void stopsRightAfterTheStart() {
    MemorySink sink;
    Recorder recorder(sink);
    recorder.addPicture(squareAt(0), 0);
    const Result result = recorder.stop(0);
    CHECK(result.clip.length() == snip::recorder::ShortestDelay);
    checkFile(sink.file, result.clip);

    MemorySink empty;
    Recorder nothing(empty);
    CHECK(nothing.stop(0).clip.frames.empty());
    CHECK(empty.file.empty());
}

// Holds up the file until it is let go, like a disk that has to wake up.
class SlowSink final : public GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        released.wait();
        inner.append(bytes);
    }
    void replaceStart(std::span<const std::byte> bytes) override { inner.replaceStart(bytes); }

    MemorySink inner;
    std::promise<void> go;
    std::shared_future<void> released = go.get_future().share();
};

void losesNothingWhenWritingIsSlow() {
    SlowSink sink;
    Recorder recorder(sink);
    for (std::uint32_t i = 0; i < 60; ++i) {
        recorder.addPicture(squareAt(i * 2), static_cast<int>(i) * 3);
    }
    CHECK(sink.inner.file.empty());
    sink.go.set_value();
    const Result result = recorder.stop(180);
    CHECK(result.clip.frames.size() == 60);
    checkFile(sink.inner.file, result.clip);
}

void leavesFramesOutWhenKeepingIsSlow() {
    class SlowRoom final : public BlockSource {
    public:
        explicit SlowRoom(std::shared_future<void> go) : go_(std::move(go)) {}
        std::span<std::byte> newBlock() override {
            go_.wait();
            return room_.newBlock();
        }

    private:
        HeapBlocks room_;
        std::shared_future<void> go_;
    };
    std::promise<void> go;
    MemorySink sink;
    Recorder recorder(sink, std::make_unique<SlowRoom>(go.get_future().share()));
    for (std::uint32_t i = 0; i < 30; ++i) {
        recorder.pipeline.add({.changed = patchOf(squareAt(i * 4)),
                               .pointer = {},
                               .start = Hundredths{static_cast<int>(i) * 3}});
    }
    // Only the pointer moved, but the newest picture must not be lost.
    recorder.pipeline.add({.changed = {}, .pointer = {.shape = {}, .left = 1}, .start = Hundredths{88}});
    go.set_value();
    const Result result = recorder.stop(90);
    CHECK(result.clip.frames.size() >= 8 && result.clip.frames.size() <= 9);
    CHECK(sameColors(FrameRenderer(result.clip).render(result.clip.frames.back()), squareAt(29 * 4)));
    CHECK(result.clip.length() == Hundredths{90});
    checkFile(sink.file, result.clip);
}

// What the screen shows over and over makes one frame, however often it is captured.
void keepsNoFrameWithoutAChange() {
    MemorySink sink;
    Recorder recorder(sink);
    const auto arrow = whiteSquare(3);
    for (int i = 0; i < 12; ++i) {
        recorder.add({.changed = patchOf(squareAt(i < 6 ? 0 : 50)),
                      .pointer = {.shape = arrow, .left = i / 3 * 10, .top = 0},
                      .start = Hundredths{i * 4}});
    }
    const Result result = recorder.stop(48);
    CHECK(result.clip.frames.size() == 4);
    CHECK(result.clip.length() == Hundredths{48});
    checkFile(sink.file, result.clip);
}

// After a crash the file must have everything but the newest frame, also when the screen
// stood still for a while before it.
void writesWhileNothingMoves() {
    class CountingSink final : public GifSink {
    public:
        void append(std::span<const std::byte>) override { ++pieces; }
        void replaceStart(std::span<const std::byte>) override {}
        std::atomic<int> pieces = 0;
    };
    CountingSink sink;
    Recorder recorder(sink);
    constexpr int Frames = 5;
    for (int i = 0; i < Frames; ++i) {
        recorder.addPicture(squareAt(static_cast<std::uint32_t>(i) * 9), i * 2);
    }
    constexpr int StartOfFile = 1;
    for (int i = 0; i < 6000 && sink.pieces < StartOfFile + Frames - 1; ++i) {
        std::this_thread::sleep_for(10ms);
    }
    CHECK(sink.pieces == StartOfFile + Frames - 1);
    (void)recorder.stop(100);
    CHECK(sink.pieces == StartOfFile + Frames + 1);
}

void keepsTheClipWhenTheDiskIsFull() {
    FullDisk disk(2000);
    Recorder recorder(disk);
    for (std::uint32_t i = 0; i < 60; ++i) {
        recorder.addPicture(squareAt(i * 2), static_cast<int>(i) * 3);
    }
    const Result result = recorder.stop(180);
    CHECK(recorder.pipeline.hasFailed());
    CHECK(result.writingFailed && !result.keepingFailed);
    CHECK(throws<std::runtime_error>([&] { std::rethrow_exception(result.writingFailed); }));
    CHECK(result.clip.frames.size() == 60);

    MemorySink elsewhere;
    CHECK(writeGif(result.clip, elsewhere, recorder.threads, {}).has_value());
    checkFile(elsewhere.file, result.clip);
}

void finishesTheFileWhenMemoryIsFull() {
    Random random(1);
    MemorySink sink;
    Recorder recorder(sink, std::make_unique<LittleRoom>(300'000));
    for (int i = 0; !recorder.pipeline.hasFailed(); ++i) {
        recorder.pipeline.add(
            {.changed = patchOf(paint(Width, Height, [&](auto, auto) { return random.below(4) * 0x112233; })),
             .pointer = {},
             .start = Hundredths{i * 2}});
        std::this_thread::sleep_for(1ms);
    }
    const Result result = recorder.stop(1000);
    CHECK(result.keepingFailed && !result.writingFailed);
    CHECK(!result.clip.frames.empty());
    CHECK(result.clip.length() == Hundredths{1000});
    checkFile(sink.file, result.clip);
}

// The report of a long recording takes memory itself. Without any the app must not end.
void reportsAlsoWithoutMemory() {
    MemorySink sink;
    EncodingThreads threads(2);
    std::promise<std::exception_ptr> kept;
    int calls = 0;
    RecordingPipeline pipeline(std::make_shared<PictureStore>(Width, Height), true, sink, threads,
                               {.kept =
                                    [&](const Clip& clip, const std::exception_ptr& failure) {
                                        if (++calls == 1) {
                                            throw std::bad_alloc();
                                        }
                                        CHECK(clip.frames.empty());
                                        kept.set_value(failure);
                                    },
                                .written = [](const std::exception_ptr&) {}});
    pipeline.add({.changed = patchOf(squareAt(0)), .pointer = {}, .start = Hundredths{0}});
    pipeline.stop(Hundredths{10});
    const std::exception_ptr failure = kept.get_future().get();
    CHECK(throws<std::bad_alloc>([&] { std::rethrow_exception(failure); }));
}

// More threads work after the last frame than before. That must not show.
void writesTheSameWithAnyNumberOfThreads() {
    const auto record = [](std::size_t threadCount) {
        Random random(12);
        MemorySink sink;
        Recorder recorder(sink, std::make_unique<HeapBlocks>(), threadCount);
        for (int i = 0; i < 40; ++i) {
            recorder.addPicture(paint(Width, Height,
                                      [&](std::uint32_t x, std::uint32_t y) {
                                          return Rgb{(x + y) % 256 << 16 | y << 8 | random.below(40)};
                                      }),
                                i * 2);
        }
        (void)recorder.stop(80);
        return std::move(sink.file);
    };
    const auto file = record(1);
    for (const std::size_t threadCount : {2U, 5U, 7U, 8U, 15U}) {
        CHECK(record(threadCount) == file);
    }
}

void canBeThrownAway() {
    for (const auto wait : {0ms, 1ms, 5ms, 20ms}) {
        MemorySink sink;
        auto store = std::make_shared<PictureStore>(Width, Height);
        EncodingThreads threads(2);
        bool reported = false;
        {
            RecordingPipeline pipeline(std::move(store), true, sink, threads,
                                       {.kept = [&](auto&&, auto&&) { reported = true; },
                                        .written = [&](auto&&) { reported = true; }});
            for (std::uint32_t i = 0; i < 8; ++i) {
                pipeline.add({.changed = patchOf(squareAt(i)),
                              .pointer = {},
                              .start = Hundredths{static_cast<int>(i) * 2}});
            }
            std::this_thread::sleep_for(wait);
        }
        CHECK(!reported);
    }
}

void writesAnEditedClip() {
    MemorySink sink;
    Recorder recorder(sink);
    for (std::uint32_t i = 0; i < 20; ++i) {
        recorder.addPicture(squareAt(i * 5), static_cast<int>(i) * 5);
    }
    Clip clip = recorder.stop(100).clip;
    clip.trimTo({.first = 2, .count = 9});
    clip.removeEveryOther();
    clip.playsBackAndForth = true;
    clip.view.crop = {.left = 10, .top = 20, .right = 90, .bottom = 60};
    clip.view.scaleTo(50);
    MemorySink edited;
    CHECK(writeGif(clip, edited, recorder.threads, {}).has_value());
    const Gif gif = readGif(edited.file);
    CHECK(gif.width == 40 && gif.height == 20);
    checkFile(edited.file, clip);

    std::stop_source stop;
    stop.request_stop();
    MemorySink given;
    CHECK(!writeGif(clip, given, recorder.threads, stop.get_token()).has_value());
}

}  // namespace

int main() {
    writesWhatWasCaptured();
    stopsRightAfterTheStart();
    losesNothingWhenWritingIsSlow();
    leavesFramesOutWhenKeepingIsSlow();
    keepsNoFrameWithoutAChange();
    writesWhileNothingMoves();
    keepsTheClipWhenTheDiskIsFull();
    finishesTheFileWhenMemoryIsFull();
    reportsAlsoWithoutMemory();
    writesTheSameWithAnyNumberOfThreads();
    canBeThrownAway();
    writesAnEditedClip();
    return checkResult();
}
