#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/FrameRenderer.h"
#include "recorder/PointerTracker.h"
#include "recorder/Recorder.h"
#include "recorder/gif/GifRepair.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::Image;
using snip::recorder::Clip;
using snip::recorder::FrameRenderer;
using snip::recorder::Patch;
using snip::recorder::PictureStore;
using snip::recorder::PointerPlace;
using snip::recorder::PointerTracker;
using snip::recorder::Recorder;
using snip::recorder::RecordingEnd;
using snip::recorder::ShortestDelay;
using snip::recorder::TileSet;
using snip::recorder::gif::EncodingThreads;
using snip::recorder::gif::GifSink;
using Time = Recorder::Time;

namespace {

constexpr std::uint32_t Width = 40;
constexpr std::uint32_t Height = 30;
constexpr Time Start = 1000s;

// The whole picture is new, and it is made once somebody reads it.
Recorder::News allOf(std::function<Image()> make) {
    return {.tiles = TileSet::all({.width = Width, .height = Height}), .read = [make = std::move(make)](Patch& tiles) { tiles.fill(make()); }};
}

struct Result {
    std::string order;  // the first letter of each report
    std::optional<RecordingEnd> ended;
    Clip clip;
    std::exception_ptr keepingFailed;
    std::exception_ptr writingFailed;
};

// A recorder in front of a made-up screen, on a clock that only goes when it is told to.
struct Desk {
    explicit Desk(GifSink& sink, std::unique_ptr<snip::recorder::BlockSource> blocks =
                                     std::make_unique<snip::recorder::HeapBlocks>())
        : recorder({.store = std::make_shared<PictureStore>(Width, Height, std::move(blocks)),
                    .step = Hundredths{5},
                    .redraw = 1ms,
                    .now = [this] { return Recorder::Moment{.time = time, .asleep = asleep}; },
                    .prepareWriting = {}},
                   sink, threads,
                   {.ended =
                        [this](RecordingEnd reason) {
                            result.order += 'e';
                            result.ended = reason;
                            isOver = true;
                        },
                    .kept =
                        [this](Clip clip, std::exception_ptr failure) {
                            result.order += 'k';
                            result.clip = std::move(clip);
                            result.keepingFailed = std::move(failure);
                            kept.set_value();
                        },
                    .written =
                        [this](std::exception_ptr failure) {
                            result.writingFailed = std::move(failure);
                            written.set_value();
                        }}) {}

    // The whole area gets this color. Returns once that is recorded.
    void show(Time at, Rgb color, const PointerPlace& pointer = {}) {
        const int before = recorder.effort().frames;
        look(at, color, pointer);
        waitForMoreThan(before);
    }
    void waitForMoreThan(int frames) {
        while (recorder.effort().frames <= frames) {
            std::this_thread::sleep_for(1ms);
        }
    }
    void look(Time at, Rgb color, const PointerPlace& pointer = {}) {
        time = Start + at;
        recorder.look(time, pointer, allOf([color] { return plain(Width, Height, color); }));
    }
    void movePointer(Time at, const PointerPlace& pointer) {
        time = Start + at;
        recorder.look(std::nullopt, pointer, {});
    }
    Result finished() {
        kept.get_future().wait();
        written.get_future().wait();
        return std::move(result);
    }

    std::atomic<Time> time = Start;
    std::atomic<Time> asleep = Time{0};
    std::atomic<bool> isOver = false;  // by itself
    Result result;
    std::promise<void> kept;
    std::promise<void> written;
    EncodingThreads threads{2};
    Recorder recorder;  // last, so that it ends before the rest goes
};

Rgb colorOf(const Clip& clip, std::size_t frame) {
    return colorAt(FrameRenderer(clip).render(clip.frames.at(frame)), 0);
}

std::vector<int> delaysOf(const Clip& clip) {
    std::vector<int> delays;
    for (const auto& frame : clip.frames) {
        delays.push_back(frame.delay.count());
    }
    return delays;
}

void recordsWhatItIsShown() {
    const auto arrow = whiteSquare(3);
    MemorySink sink;
    Desk desk(sink);
    desk.show(5ms, 0x112233);
    desk.show(100ms, 0x445566);
    desk.movePointer(200ms, {.shape = arrow, .left = 10, .top = 10});
    desk.waitForMoreThan(2);
    desk.recorder.pause(Start + 300ms);
    desk.look(400ms, 0x999999);  // not recorded
    desk.time = Start + 10s;
    desk.recorder.resume();
    desk.show(10s + 100ms, 0x778899, {.shape = arrow, .left = 10, .top = 10});
    desk.recorder.stop(Start + 10s + 250ms);
    const Result result = desk.finished();
    CHECK(!result.keepingFailed && !result.writingFailed && !result.ended);
    CHECK(delaysOf(result.clip) == std::vector<int>({10, 10, 20, 15}));
    CHECK(colorOf(result.clip, 0) == 0x112233);
    CHECK(colorOf(result.clip, 1) == 0x445566);
    CHECK(result.clip.frames[2].pointer.shape == arrow);
    CHECK(colorOf(result.clip, 3) == 0x778899);
    CHECK(readGif(sink.file).frames.size() == 4);
    CHECK(desk.recorder.effort().leftOut == 0);
}

void saysHowItGoes() {
    MemorySink sink;
    Desk desk(sink);
    const auto now = [&](Time at) {
        desk.time = Start + at;
        const Recorder::Progress progress = desk.recorder.progress();
        return std::vector<int>{static_cast<int>(progress.length.count()), progress.frames, progress.framesPerSecond};
    };
    CHECK(now(0ms) == std::vector({2, 0, 0}));
    for (int i = 0; i < 10; ++i) {
        desk.show(i * 50ms, static_cast<Rgb>(i));
    }
    CHECK(now(500ms) == std::vector({50, 10, 20}));  // as many as 20 a second, although it isn't over yet
    CHECK(now(1000ms) == std::vector({100, 10, 9}));
    CHECK(now(1250ms) == std::vector({125, 10, 4}));
    CHECK(now(3000ms) == std::vector({300, 10, 0}));  // nothing changes
    desk.show(3100ms, 0x112233);
    CHECK(now(3200ms) == std::vector({320, 11, 1}));
    desk.recorder.stop(Start + 4s);
    CHECK(now(9s) == std::vector({400, 11, 1}));
    CHECK(desk.finished().clip.frames.size() == 11);
}

// What is on the screen when Stop is pressed is in the GIF, also when nobody has read it yet.
void waitsForTheLastLook() {
    for (int round = 0; round < 50; ++round) {
        MemorySink sink;
        Desk desk(sink);
        desk.show(0ms, 0x000001);
        desk.look(100ms, 0x000002);
        desk.recorder.stop(Start + 150ms);
        const Result result = desk.finished();
        CHECK(delaysOf(result.clip) == std::vector<int>({10, 5}));
        CHECK(colorOf(result.clip, 1) == 2);
    }
}

void keepsTheNewestWhenReadingIsSlow() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x000001);
    std::promise<void> reading;
    std::promise<void> go;
    desk.time = Start + 100ms;
    desk.recorder.look(desk.time.load(), {}, allOf([&] {
        reading.set_value();
        go.get_future().wait();
        return plain(Width, Height, 0x000002);
    }));
    reading.get_future().wait();
    desk.look(200ms, 0x000003);
    desk.look(300ms, 0x000004);
    desk.movePointer(400ms, {.shape = whiteSquare(1), .left = 5, .top = 5});  // with the picture before
    go.set_value();
    desk.recorder.stop(Start + 500ms);
    const Result result = desk.finished();
    CHECK(delaysOf(result.clip) == std::vector<int>({10, 30, 10}));
    CHECK(colorOf(result.clip, 1) == 2);
    CHECK(colorOf(result.clip, 2) == 4);
    CHECK(result.clip.frames[2].pointer.shape != nullptr);
    CHECK(desk.recorder.effort().leftOut == 2);
}

// The first look has the time 0. If another one takes its place, the GIF still starts with that.
void startsAtZeroWithoutTheFirstLook() {
    for (int round = 0; round < 40; ++round) {
        MemorySink sink;
        Desk desk(sink);
        desk.look(49ms, 0x000001);  // at once followed by others, so that some are left out
        desk.look(50ms, 0x000002);
        desk.look(100ms, 0x000003);
        desk.look(1000ms, 0x000004);
        desk.recorder.stop(Start + 1030ms);
        const Result result = desk.finished();
        CHECK(!result.keepingFailed && !result.writingFailed);
        CHECK(result.clip.length() == Hundredths{103});
        CHECK(colorOf(result.clip, result.clip.frames.size() - 1) == 4);
        CHECK(readGif(sink.file).frames.size() == result.clip.frames.size());
    }
}

// Undo has to give exactly what Stop would have given.
// Windows asks for an administrator, for example. Nothing of that is in the GIF, and what changed meanwhile
// comes with the next picture, also if that is only said to be new somewhere else.
void goesOnWhenTheScreenIsTaken() {
    using News = Recorder::News;
    const TileSet none({.width = Width, .height = Height});
    MemorySink sink;
    Desk desk(sink);
    const PointerPlace pointer{.shape = whiteSquare(1), .left = 5, .top = 5};
    const auto look = [&](Time at, News news) {
        desk.time = Start + at;
        desk.recorder.look(desk.time.load(), {}, std::move(news));
    };
    const auto waitUntilLeftOut = [&](int frames) {
        while (desk.recorder.effort().leftOut < frames) {
            std::this_thread::sleep_for(1ms);
        }
    };
    const auto cannot = [](Patch&) { throw Recorder::NotShown(); };
    std::atomic<std::size_t> asked = 0;  // how many tiles
    const auto showing = [&](Rgb color) {
        return News{.tiles = none, .read = [&asked, color](Patch& tiles) {
                        asked = tiles.tiles().count();
                        tiles.fill(plain(Width, Height, color));
                    }};
    };
    // Right at the start. The pointer alone is no frame, as long as there is no picture.
    look(0ms, {.tiles = none, .read = cannot});
    waitUntilLeftOut(1);
    desk.movePointer(50ms, pointer);
    waitUntilLeftOut(2);
    look(100ms, showing(0x000001));
    desk.waitForMoreThan(0);
    CHECK(asked.exchange(0) == TileSet::all(none.grid()).count());

    // In the middle, while the next picture waits already.
    std::promise<void> reading;
    std::promise<void> go;
    look(200ms, {.tiles = TileSet::all(none.grid()), .read = [&](Patch&) {
                     reading.set_value();
                     go.get_future().wait();
                     throw Recorder::NotShown();
                 }});
    reading.get_future().wait();
    look(300ms, showing(0x000002));
    go.set_value();
    desk.waitForMoreThan(1);
    CHECK(asked == TileSet::all(none.grid()).count());
    desk.recorder.stop(Start + 400ms);
    const Result result = desk.finished();
    CHECK(!result.ended && !result.keepingFailed && !result.writingFailed);
    // As always, the GIF starts with the first frame that there is.
    CHECK(delaysOf(result.clip) == std::vector<int>({30, 10}) && colorOf(result.clip, 0) == 1 && colorOf(result.clip, 1) == 2);
    CHECK(!result.clip.frames[0].pointer.shape && desk.recorder.effort().leftOut == 3);
}

// Nothing of the person's desktop was ever there.
void endsWithoutAFrameIfTheScreenStaysTaken() {
    MemorySink sink;
    Desk desk(sink);
    desk.recorder.look(desk.time.load(), {}, {.tiles = TileSet::all({.width = Width, .height = Height}), .read = [](Patch&) { throw Recorder::NotShown(); }});
    desk.recorder.stop(Start + 100ms);
    const Result result = desk.finished();
    CHECK(result.clip.frames.empty() && !result.keepingFailed && !result.writingFailed && sink.file.empty());
}

void finishesACanceledRecording() {
    const auto record = [](bool cancels) {
        MemorySink sink;
        Desk desk(sink);
        desk.show(0ms, 0x102030);
        desk.show(100ms, 0x405060);
        if (cancels) {
            desk.recorder.cancel(Start + 300ms);
            CHECK(desk.recorder.isCanceled());
            desk.look(400ms, 0xFFFFFF);
            desk.recorder.endUnseen(RecordingEnd::Locked);  // it was over before
            std::this_thread::sleep_for(20ms);
            CHECK(desk.result.order.empty());
            desk.time = Start + 5s;
            desk.recorder.takeBackCancel();
            desk.recorder.takeBackCancel();
        } else {
            desk.recorder.stop(Start + 300ms);
        }
        const Result result = desk.finished();
        CHECK(delaysOf(result.clip) == std::vector<int>({10, 20}));
        CHECK(!result.ended);
        return sink.file;
    };
    CHECK(record(true) == record(false));
}

void saysWhyItEndedByItself() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x102030);
    desk.time = Start + 1s;
    desk.recorder.lose();
    desk.time = Start + 2s;
    desk.recorder.endUnseen(RecordingEnd::Locked);
    desk.recorder.stop(Start + 3s);
    const Result result = desk.finished();
    CHECK(result.order == "ek");
    CHECK(result.ended == RecordingEnd::Locked);
    CHECK(delaysOf(result.clip) == std::vector<int>({100}));
    CHECK(readGif(sink.file).frames.at(0).delay == 100);
}

void leavesSleepOut() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x102030);
    desk.asleep = Time{3h};
    desk.look(3h + 2s, 0x405060);  // the first that anybody hears of the sleep
    const Result result = desk.finished();
    CHECK(result.ended == RecordingEnd::Slept);
    CHECK(delaysOf(result.clip) == std::vector<int>({200}));
    CHECK(sameColors(readGif(sink.file).frames.at(0).picture, plain(Width, Height, 0x102030)));
}

// Fails after so many bytes, with the reason that Windows gives for it.
class FullPartition final : public GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        if (bytes.size() > room_) {
            throw std::system_error(std::make_error_code(std::errc::no_space_on_device));
        }
        room_ -= bytes.size();
    }
    void replaceStart(std::span<const std::byte>) override {}

private:
    std::size_t room_ = 1500;
};

void endsWhenTheDiskIsFull() {
    FullPartition sink;
    Desk desk(sink);
    Rgb color = 1;
    desk.show(0ms, color);
    for (Time at = 100ms; !desk.isOver; at += 100ms) {  // the screen goes on until it is over
        desk.look(at, ++color);
        std::this_thread::sleep_for(1ms);
    }
    const Result result = desk.finished();
    CHECK(result.order == "ek");
    CHECK(result.ended == RecordingEnd::DiskFull);
    CHECK(result.writingFailed && !result.keepingFailed);
    CHECK(!result.clip.frames.empty() && colorOf(result.clip, 0) == 1);
}

void endsWhenReadingFails() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x102030);
    desk.time = Start + 1s;
    desk.recorder.look(desk.time.load(), {}, allOf([]() -> Image { throw std::runtime_error("the graphics chip was reset"); }));
    const Result result = desk.finished();
    CHECK(result.order == "ek");
    CHECK(result.ended == RecordingEnd::Failed);
    CHECK(!result.keepingFailed && !result.writingFailed);
    // The lost picture had its place in time already, and that lasts at least two hundredths.
    CHECK(delaysOf(result.clip) == std::vector<int>({102}));
    CHECK(readGif(sink.file).frames.size() == 1);
}

void endsWithoutAFrame() {
    MemorySink sink;
    Desk desk(sink);
    desk.recorder.lose();
    desk.recorder.stop(Start + 1s);
    const Result result = desk.finished();
    CHECK(result.clip.frames.empty() && !result.keepingFailed && !result.writingFailed);
    CHECK(sink.file.empty());
}

void canBeThrownAwayAnyTime() {
    for (int moment = 0; moment < 5; ++moment) {
        for (const auto wait : {0ms, 2ms}) {
            MemorySink sink;
            std::atomic<int> reports = 0;
            {
                EncodingThreads threads(2);
                Recorder recorder({.store = std::make_shared<PictureStore>(Width, Height),
                                   .step = Hundredths{5},
                                   .redraw = 1ms,
                                   .now = [] { return Recorder::Moment{.time = Start}; },
                                   .prepareWriting = {}},
                                  sink, threads,
                                  {.ended = [&](RecordingEnd) { ++reports; },
                                   .kept = [&](const Clip&, const std::exception_ptr&) { ++reports; },
                                   .written = [&](const std::exception_ptr&) { ++reports; }});
                for (int i = 0; i < moment; ++i) {
                    recorder.look(Start, {}, allOf([i] {
                        std::this_thread::sleep_for(1ms);
                        return plain(Width, Height, static_cast<Rgb>(i));
                    }));
                }
                if (moment == 3) {
                    recorder.pause(Start);
                } else if (moment == 4) {
                    recorder.cancel(Start);
                }
                std::this_thread::sleep_for(wait);
            }
            CHECK(reports == 0);
        }
    }
}

// ---- Rescue ----

// The thread that made the recording is stuck and hears nothing, so all of this happens on
// another one.
Recorder::Rescue rescueElsewhere(Recorder& recorder, std::chrono::milliseconds longest) {
    return std::async(std::launch::async, [&] { return recorder.rescue(longest); }).get();
}

void rescuesTheRecordingOfAStuckApp() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x102030);
    desk.look(100ms, 0x405060);  // nobody may have read it yet
    desk.time = Start + 300ms;
    CHECK(rescueElsewhere(desk.recorder, 20s) == Recorder::Rescue::Complete);
    const Gif gif = readGif(sink.file);
    CHECK(gif.frames.size() == 2 && gif.frames[1].delay == 20);
    CHECK(rescueElsewhere(desk.recorder, 20s) == Recorder::Rescue::Complete);  // once more
    CHECK(desk.finished().ended == RecordingEnd::Restarted);
}

void rescuesWhatWasStoppedBefore() {
    MemorySink sink;
    Desk desk(sink);
    desk.show(0ms, 0x102030);
    desk.recorder.stop(Start + 100ms);
    desk.time = Start + 9s;
    CHECK(rescueElsewhere(desk.recorder, 20s) == Recorder::Rescue::Complete);
    CHECK(readGif(sink.file).frames.at(0).delay == 10);
    CHECK(!desk.finished().ended);
}

class NoRoom final : public snip::recorder::BlockSource {
public:
    std::span<std::byte> newBlock() override { throw std::bad_alloc(); }
};

void rescuesNothingAfterACancel() {
    MemorySink sink;
    {
        Desk desk(sink);
        desk.show(0ms, 0x102030);
        desk.recorder.cancel(Start + 100ms);
        CHECK(rescueElsewhere(desk.recorder, 20s) == Recorder::Rescue::Nothing);
        CHECK(desk.result.order.empty());
    }
    CHECK(sink.file.empty() || sink.file.back() != std::byte{0x3B});  // nobody writes any more

    MemorySink empty;
    Desk withoutFrame(empty);
    CHECK(rescueElsewhere(withoutFrame.recorder, 20s) == Recorder::Rescue::Nothing);

    // There was a frame, but no room for it.
    MemorySink stillEmpty;
    Desk withoutRoom(stillEmpty, std::make_unique<NoRoom>());
    withoutRoom.show(0ms, 0x102030);
    CHECK(rescueElsewhere(withoutRoom.recorder, 20s) == Recorder::Rescue::Nothing);
    CHECK(stillEmpty.file.empty());
}

// A disk that takes a while for everything after the start of the file.
class SlowDisk final : public GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        if (pieces_++ > 1) {
            std::this_thread::sleep_for(150ms);  // before the lock, or file() would hardly ever get it
        }
        const std::scoped_lock lock(mutex_);
        inner_.append(bytes);
    }
    void replaceStart(std::span<const std::byte> bytes) override {
        const std::scoped_lock lock(mutex_);
        inner_.replaceStart(bytes);
    }
    [[nodiscard]] std::vector<std::byte> file() {
        const std::scoped_lock lock(mutex_);
        return inner_.file;
    }

private:
    std::mutex mutex_;
    int pieces_ = 0;
    MemorySink inner_;
};

void givesUpWhenTheTimeIsOver() {
    SlowDisk disk;
    Desk desk(disk);
    for (int i = 0; i < 6; ++i) {
        desk.show(i * 100ms, static_cast<Rgb>(i + 1));
    }
    CHECK(rescueElsewhere(desk.recorder, 50ms) == Recorder::Rescue::Unfinished);
    std::vector<std::byte> file = disk.file();  // as the next start finds it
    std::istringstream in(std::string(reinterpret_cast<const char*>(file.data()), file.size()));
    const auto length = static_cast<std::ptrdiff_t>(snip::recorder::gif::wholeFramesLength(in));
    CHECK(length > 0);
    file.erase(file.begin() + length, file.end());
    file.push_back(std::byte{0x3B});
    const Gif gif = readGif(file);
    CHECK(!gif.frames.empty() && gif.frames.size() < 6);
    CHECK(sameColors(gif.frames[0].picture, plain(Width, Height, 1)));

    FullPartition full;
    Desk failing(full);
    Rgb color = 1;
    failing.show(0ms, color);
    for (Time at = 100ms; !failing.isOver; at += 100ms) {
        failing.look(at, ++color);
        std::this_thread::sleep_for(1ms);
    }
    const auto start = std::chrono::steady_clock::now();
    CHECK(rescueElsewhere(failing.recorder, 20s) == Recorder::Rescue::Unfinished);
    CHECK(std::chrono::steady_clock::now() - start < 10s);  // it knows at once
}

// Whatever happens in the same moment, there is one end, and one answer that is true.
void standsAnythingAtTheSameTime() {
    for (int round = 0; round < 60; ++round) {
        MemorySink sink;
        Desk desk(sink);
        desk.show(0ms, 0x102030);
        desk.look(100ms, 0x405060);
        desk.time = Start + 200ms;
        auto rescue = std::async(std::launch::async, [&] { return desk.recorder.rescue(20s); });
        switch (round % 4) {
            case 0: desk.recorder.stop(Start + 200ms); break;
            case 1: desk.recorder.cancel(Start + 200ms); break;
            case 2: desk.recorder.fail(std::make_exception_ptr(std::runtime_error("no"))); break;
            default: desk.recorder.endUnseen(RecordingEnd::Locked); break;
        }
        const Recorder::Rescue answer = rescue.get();
        if (desk.recorder.isCanceled()) {
            CHECK(answer == Recorder::Rescue::Nothing);
        } else {
            CHECK(answer == Recorder::Rescue::Complete);
            CHECK(readGif(sink.file).frames.size() == 2);
        }
    }
}

// The app wakes up after all and throws the recording away while the watchdog waits.
void letsGoOfTheWatchdog() {
    SlowDisk disk;
    std::future<Recorder::Rescue> rescue;
    {
        Desk desk(disk);
        for (int i = 0; i < 8; ++i) {
            desk.show(i * 100ms, static_cast<Rgb>(i + 1));
        }
        std::promise<void> started;
        rescue = std::async(std::launch::async, [&] {
            started.set_value();
            return desk.recorder.rescue(200s);
        });
        started.get_future().wait();
        std::this_thread::sleep_for(20ms);
    }
    CHECK(rescue.wait_for(30s) == std::future_status::ready);  // long before its time was up
    CHECK(rescue.get() == Recorder::Rescue::Unfinished);
}

// ---- The pointer ----

snip::capture::PointerShape square(std::uint32_t side, unsigned char value) {
    return {.kind = snip::capture::PointerShape::Kind::Color,
            .width = side,
            .height = side,
            .stride = std::size_t{side} * 4,
            .hotspot = {},
            .bytes = std::vector<std::byte>(std::size_t{side} * side * 4, static_cast<std::byte>(value))};
}

void placesThePointer() {
    PointerTracker tracker({100, 50, 300, 150});
    const auto shape = std::make_shared<const snip::capture::PointerShape>(square(8, 0xFF));
    const PointerPlace inside = tracker.placeOf({.shape = shape, .corner = {120, 60}, .visible = true});
    CHECK(inside.shape && inside.shape->width() == 8 && inside.left == 20 && inside.top == 10);
    const PointerPlace edge = tracker.placeOf({.shape = shape, .corner = {93, 43}, .visible = true});
    CHECK(edge.shape && edge.left == -7 && edge.top == -7);

    const PointerPlace nowhere;
    CHECK(tracker.placeOf({.shape = shape, .corner = {120, 60}, .visible = false}) == nowhere);
    CHECK(tracker.placeOf({.shape = nullptr, .corner = {120, 60}, .visible = true}) == nowhere);
    CHECK(tracker.placeOf({.shape = shape, .corner = {92, 60}, .visible = true}) == nowhere);
    CHECK(tracker.placeOf({.shape = shape, .corner = {120, 150}, .visible = true}) == nowhere);

    // The same arrow again after another shape is still the same.
    const auto other = std::make_shared<const snip::capture::PointerShape>(square(8, 0x80));
    const auto again = std::make_shared<const snip::capture::PointerShape>(square(8, 0xFF));
    CHECK(tracker.placeOf({.shape = other, .corner = {120, 60}, .visible = true}) != inside);
    CHECK(tracker.placeOf({.shape = again, .corner = {120, 60}, .visible = true}) == inside);

    auto broken = square(8, 0xFF);
    broken.bytes.resize(10);
    const auto brokenShape = std::make_shared<const snip::capture::PointerShape>(std::move(broken));
    CHECK(tracker.placeOf({.shape = brokenShape, .corner = {120, 60}, .visible = true}) == nowhere);

    // An animated pointer may not pile up.
    for (unsigned i = 0; i < 200; ++i) {
        const auto frame = std::make_shared<const snip::capture::PointerShape>(
            square(4, static_cast<unsigned char>(i)));
        CHECK(tracker.placeOf({.shape = frame, .corner = {120, 60}, .visible = true}).shape != nullptr);
    }
}

void readsEveryKindOfPointer() {
    using Kind = snip::capture::PointerShape::Kind;
    PointerTracker tracker({0, 0, 4, 1});
    const auto drawn = [&](Kind kind, std::uint32_t width, std::size_t stride, std::vector<std::byte> bytes) {
        const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
            .kind = kind, .width = width, .height = 1, .stride = stride, .hotspot = {}, .bytes = std::move(bytes)});
        Image image = plain(1, 1, 0x204060);
        const PointerPlace place = tracker.placeOf({.shape = shape, .corner = {0, 0}, .visible = true});
        place.shape->draw(image, 0, 0);
        return colorAt(image, 0);
    };
    const std::vector<std::byte> white(4, std::byte{0xFF});
    CHECK(drawn(Kind::Color, 1, 4, white) == 0xFFFFFF);
    CHECK(drawn(Kind::MaskedColor, 1, 4, white) == 0xDFBF9F);
    CHECK(drawn(Kind::Monochrome, 8, 1, {std::byte{0xFF}, std::byte{0xFF}}) == 0xDFBF9F);
}

}  // namespace

int main() {
    recordsWhatItIsShown();
    saysHowItGoes();
    waitsForTheLastLook();
    keepsTheNewestWhenReadingIsSlow();
    startsAtZeroWithoutTheFirstLook();
    goesOnWhenTheScreenIsTaken();
    endsWithoutAFrameIfTheScreenStaysTaken();
    finishesACanceledRecording();
    saysWhyItEndedByItself();
    leavesSleepOut();
    endsWhenTheDiskIsFull();
    endsWhenReadingFails();
    endsWithoutAFrame();
    canBeThrownAwayAnyTime();
    rescuesTheRecordingOfAStuckApp();
    rescuesWhatWasStoppedBefore();
    rescuesNothingAfterACancel();
    givesUpWhenTheTimeIsOver();
    standsAnythingAtTheSameTime();
    letsGoOfTheWatchdog();
    placesThePointer();
    readsEveryKindOfPointer();
    return checkResult();
}
