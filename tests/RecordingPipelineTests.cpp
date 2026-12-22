#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/ClipWriter.h"
#include "recorder/FrameRenderer.h"
#include "recorder/RecordingPipeline.h"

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
using snip::recorder::PointerShape;
using snip::recorder::RecordingPipeline;
using snip::recorder::RecordingResult;
using snip::recorder::View;
using snip::recorder::gif::EncodingThreads;
using snip::recorder::gif::GifSink;

namespace {

constexpr std::uint32_t Width = 160;
constexpr std::uint32_t Height = 120;
constexpr View WholeView{.crop = {.left = 0, .top = 0, .right = Width, .bottom = Height}};

// Everything a recording needs, and a wait for its end.
struct Recorder {
    explicit Recorder(GifSink& sink, std::unique_ptr<BlockSource> blocks = std::make_unique<HeapBlocks>())
        : store(Width, Height, std::move(blocks)),
          pipeline(store, WholeView, sink, threads, [this] { finished.set_value(); }) {}

    void add(CapturedFrame frame) {
        CapturedFrame copy = frame;
        while (!pipeline.add(std::move(copy))) {
            std::this_thread::sleep_for(1ms);
            copy = frame;
        }
    }
    void addPicture(const Image& image, int start) {
        add({.picture = image, .pointer = {}, .start = Hundredths{start}});
    }
    RecordingResult stop(int length) {
        pipeline.stop(Hundredths{length});
        finished.get_future().wait();
        return pipeline.takeResult();
    }

    std::promise<void> finished;
    EncodingThreads threads{2};
    PictureStore store;
    RecordingPipeline pipeline;
};

Image squareAt(std::uint32_t left) {
    return paint(Width, Height, [left](std::uint32_t x, std::uint32_t y) -> Rgb {
        return x >= left && x < left + 20 && y >= 30 && y < 50 ? 0x0078D7 : 0xF3F3F3;
    });
}

// The GIF must be whole and show the frames of the clip, with their delays.
void checkFile(const std::vector<std::byte>& file, const PictureStore& store, const Clip& clip) {
    const Gif gif = readGif(file);
    const std::vector<std::size_t> order = clip.playOrder();
    CHECK(gif.frames.size() == order.size());
    FrameRenderer renderer(store, clip.view);
    for (std::size_t i = 0; i < std::min(order.size(), gif.frames.size()); ++i) {
        CHECK(sameColors(gif.frames[i].picture, renderer.render(clip.frames[order[i]])));
        CHECK(Hundredths{gif.frames[i].delay} == clip.frames[order[i]].delay);
    }
}

void writesWhatWasCaptured() {
    MemorySink sink;
    Recorder recorder(sink);
    const std::vector<std::byte> white(std::size_t{3} * 3 * 4, std::byte{0xFF});
    const auto arrow = std::make_shared<const PointerShape>(PointerShape::fromColor(3, 3, white, 12));
    int start = 0;
    for (std::uint32_t i = 0; i < 40; ++i) {
        CapturedFrame frame{.picture = {}, .pointer = {.shape = arrow}, .start = Hundredths{start}};
        frame.pointer.left = static_cast<int>(i) * 2;
        frame.pointer.top = 35;
        if (i % 3 == 0) {
            frame.picture = squareAt(i * 3);
        }
        recorder.add(std::move(frame));
        start += 2 + static_cast<int>(i % 4);
    }
    const RecordingResult result = recorder.stop(start + 7);
    CHECK(!result.keepingFailed && !result.writingFailed && !recorder.pipeline.hasFailed());
    CHECK(result.clip.frames.size() == 40);
    CHECK(result.clip.length() == Hundredths{start + 7});
    CHECK(result.clip.frames[1].picture == result.clip.frames[0].picture);
    CHECK(recorder.pipeline.bytesWritten() == sink.file.size());
    checkFile(sink.file, recorder.store, result.clip);
}

void stopsRightAfterTheStart() {
    MemorySink sink;
    Recorder recorder(sink);
    recorder.addPicture(squareAt(0), 0);
    const RecordingResult result = recorder.stop(0);
    CHECK(result.clip.length() == snip::recorder::ShortestDelay);
    checkFile(sink.file, recorder.store, result.clip);

    MemorySink empty;
    Recorder nothing(empty);
    CHECK(nothing.stop(0).clip.frames.empty());
    CHECK(empty.file.empty());
}

// Holds up the file until it is let go, like a disk that has to wake up.
class SlowSink final : public GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        go.get_future().wait();
        go = {};
        go.set_value();
        inner.append(bytes);
    }
    void replaceStart(std::span<const std::byte> bytes) override { inner.replaceStart(bytes); }

    MemorySink inner;
    std::promise<void> go;
};

void losesNothingWhenWritingIsSlow() {
    SlowSink sink;
    Recorder recorder(sink);
    for (std::uint32_t i = 0; i < 60; ++i) {
        recorder.addPicture(squareAt(i * 2), static_cast<int>(i) * 3);
    }
    CHECK(recorder.pipeline.bytesWritten() == 0);
    sink.go.set_value();
    const RecordingResult result = recorder.stop(180);
    CHECK(result.clip.frames.size() == 60);
    checkFile(sink.inner.file, recorder.store, result.clip);
}

void leavesFramesOutWhenKeepingIsSlow() {
    class SlowRoom final : public BlockSource {
    public:
        explicit SlowRoom(std::shared_future<void> go) : go_(std::move(go)) {}
        std::span<std::byte> newBlock(std::size_t size) override {
            go_.wait();
            return room_.newBlock(size);
        }

    private:
        HeapBlocks room_;
        std::shared_future<void> go_;
    };
    std::promise<void> go;
    MemorySink sink;
    Recorder recorder(sink, std::make_unique<SlowRoom>(go.get_future().share()));
    std::size_t taken = 0;
    for (std::uint32_t i = 0; i < 30; ++i) {
        taken += recorder.pipeline.add({.picture = squareAt(i * 4),
                                        .pointer = {},
                                        .start = Hundredths{static_cast<int>(i) * 3}})
                     ? 1U
                     : 0U;
    }
    CHECK(taken >= 8 && taken <= 9);
    go.set_value();
    const RecordingResult result = recorder.stop(90);
    CHECK(result.clip.frames.size() == taken);
    CHECK(result.clip.length() == Hundredths{90});
    checkFile(sink.file, recorder.store, result.clip);
}

void keepsTheClipWhenTheDiskIsFull() {
    class FullDisk final : public GifSink {
    public:
        void append(std::span<const std::byte> bytes) override {
            written_ += bytes.size();
            if (written_ > 2000) {
                throw std::runtime_error("disk full");
            }
        }
        void replaceStart(std::span<const std::byte>) override {}

    private:
        std::size_t written_ = 0;
    };
    FullDisk disk;
    Recorder recorder(disk);
    for (std::uint32_t i = 0; i < 60; ++i) {
        recorder.addPicture(squareAt(i * 2), static_cast<int>(i) * 3);
    }
    const RecordingResult result = recorder.stop(180);
    CHECK(recorder.pipeline.hasFailed());
    CHECK(result.writingFailed && !result.keepingFailed);
    CHECK(throws<std::runtime_error>([&] { std::rethrow_exception(result.writingFailed); }));
    CHECK(result.clip.frames.size() == 60);

    MemorySink elsewhere;
    CHECK(writeGif(recorder.store, result.clip, elsewhere, recorder.threads, {}));
    checkFile(elsewhere.file, recorder.store, result.clip);
}

void finishesTheFileWhenMemoryIsFull() {
    class LittleRoom final : public BlockSource {
    public:
        std::span<std::byte> newBlock(std::size_t) override {
            if (std::exchange(used_, true)) {
                throw std::bad_alloc();
            }
            return room_.newBlock(300'000);
        }

    private:
        HeapBlocks room_;
        bool used_ = false;
    };
    Random random(1);
    MemorySink sink;
    Recorder recorder(sink, std::make_unique<LittleRoom>());
    for (int i = 0; !recorder.pipeline.hasFailed(); ++i) {
        // It may fail while a frame waits for its turn.
        (void)recorder.pipeline.add({.picture = paint(Width, Height, [&](auto, auto) {
                                         return random.below(4) * 0x112233;
                                     }),
                                     .pointer = {},
                                     .start = Hundredths{i * 2}});
        std::this_thread::sleep_for(1ms);
    }
    const RecordingResult result = recorder.stop(1000);
    CHECK(result.keepingFailed && !result.writingFailed);
    CHECK(!result.clip.frames.empty());
    CHECK(result.clip.length() == Hundredths{1000});
    checkFile(sink.file, recorder.store, result.clip);
}

void canBeThrownAway() {
    for (const auto wait : {0ms, 1ms, 5ms, 20ms}) {
        MemorySink sink;
        PictureStore store(Width, Height, std::make_unique<HeapBlocks>());
        EncodingThreads threads(2);
        bool finished = false;
        {
            RecordingPipeline pipeline(store, WholeView, sink, threads, [&] { finished = true; });
            for (std::uint32_t i = 0; i < 8; ++i) {
                (void)pipeline.add({.picture = squareAt(i), .pointer = {},
                                    .start = Hundredths{static_cast<int>(i) * 2}});
            }
            std::this_thread::sleep_for(wait);
        }
        CHECK(!finished);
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
    clip.view.percent = 50;
    MemorySink edited;
    CHECK(writeGif(recorder.store, clip, edited, recorder.threads, {}));
    const Gif gif = readGif(edited.file);
    CHECK(gif.width == 40 && gif.height == 20);
    checkFile(edited.file, recorder.store, clip);

    std::stop_source stop;
    stop.request_stop();
    MemorySink given;
    CHECK(!writeGif(recorder.store, clip, given, recorder.threads, stop.get_token()));
}

}  // namespace

int main() {
    writesWhatWasCaptured();
    stopsRightAfterTheStart();
    losesNothingWhenWritingIsSlow();
    leavesFramesOutWhenKeepingIsSlow();
    keepsTheClipWhenTheDiskIsFull();
    finishesTheFileWhenMemoryIsFull();
    canBeThrownAway();
    writesAnEditedClip();
    return checkResult();
}
