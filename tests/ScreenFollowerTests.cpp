#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/ScreenFollower.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <future>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using snip::Image;
using snip::Rect;
using snip::capture::Frame;
using snip::capture::Loss;
using snip::capture::Pointer;
using snip::capture::ScreenPicture;
using snip::recorder::Clip;
using snip::recorder::partOfPicture;
using snip::recorder::Patch;
using snip::recorder::PictureStore;
using snip::recorder::Recorder;
using snip::recorder::RecordingEnd;
using snip::recorder::ScreenFollower;
using snip::recorder::gif::EncodingThreads;
using Time = Recorder::Time;

namespace {

constexpr Time Start = 1000s;

// A second screen to the left of the first and a little higher, where a forgotten shift shows.
constexpr Rect Screen{-1920, -200, 0, 880};
constexpr Rect Area{-1900, -150, -1860, -120};  // 40 by 30
constexpr Rect Part{20, 50, 60, 80};

struct Result {
    std::optional<RecordingEnd> ended;
    Clip clip;
};

// The capture of that screen, made up. Its pictures have no pixels, only a time that says which
// color they are.
struct Desk {
    Desk()
        : recorder({.store = std::make_shared<PictureStore>(40, 30),
                    .step = Hundredths{5},
                    .redraw = 1ms,
                    .now = [this] { return Recorder::Moment{.time = time}; },
                    .prepareWriting = {}},
                   sink, threads,
                   {.ended = [this](RecordingEnd reason) { result.ended = reason; },
                    .kept = [this](Clip clip, const std::exception_ptr&) { result.clip = std::move(clip); },
                    .written = [this](const std::exception_ptr&) { written.set_value(); }}),
          follower(recorder, partOfPicture(Area, Screen), Screen,
                   [this](const ScreenPicture& picture, const Rect& part, Patch& tiles) {
                       CHECK(part == wanted);
                       ++reads;
                       tiles.fill(plain(40, 30, static_cast<Rgb>((picture.appeared - Start) / 1ms)));
                   },
                   [this] { return isLocked.load(); }) {}

    void show(Time at, std::initializer_list<Rect> changed, const Pointer& pointer = {}, const Rect& where = Screen) {
        time = Start + at;
        const auto picture = std::make_shared<const ScreenPicture>(
            ScreenPicture{.texture = nullptr, .screen = where, .appeared = Start + at});
        const std::vector<Rect> areas = changed;
        const int before = recorder.effort().frames;
        const bool concernsUs = !isLocked && std::ranges::any_of(areas, [this](const Rect& each) { return !each.intersected(wanted).empty(); });
        follower.take({.picture = picture, .pictureChanged = !areas.empty(), .changed = areas, .pointer = pointer});
        // Lets the recorder catch up, so that no look takes the place of another.
        for (int i = 0; i < 5 || (i < 60000 && concernsUs && !result.ended && recorder.effort().frames == before); ++i) {
            std::this_thread::sleep_for(1ms);
        }
    }
    Result finished() {
        written.get_future().wait();
        while (recorder.effort().frames > 0 && result.clip.frames.empty()) {
            std::this_thread::sleep_for(1ms);
        }
        return std::move(result);
    }

    Rect wanted = Part;
    std::atomic<Time> time = Start;
    std::atomic<int> reads = 0;
    std::atomic<bool> isLocked = false;
    Result result;
    std::promise<void> written;
    MemorySink sink;
    EncodingThreads threads{2};
    Recorder recorder;
    ScreenFollower follower;
};

constexpr Rect Whole{0, 0, 1920, 1080};

void movesAreasIntoThePicture() {
    CHECK(partOfPicture(Area, Screen) == Part);
    CHECK(partOfPicture(Screen, Screen) == Whole);
    CHECK(partOfPicture({5, 6, 7, 8}, {0, 0, 1920, 1080}) == Rect(5, 6, 7, 8));
    CHECK(throws<std::invalid_argument>([] { (void)partOfPicture({-10, 0, 10, 10}, Screen); }));
    CHECK(throws<std::invalid_argument>([] { (void)partOfPicture({5, 5, 5, 9}, {0, 0, 1920, 1080}); }));
}

void readsOnlyWhatConcernsTheArea() {
    Desk desk;
    desk.show(10ms, {Whole});
    desk.show(100ms, {{0, 0, 20, 1080}, {60, 50, 100, 80}, {20, 0, 60, 50}});  // all around it
    CHECK(desk.reads == 1);
    desk.show(200ms, {{0, 0, 10, 10}, {59, 79, 100, 100}});  // one pixel of it
    CHECK(desk.reads == 2);
    desk.recorder.stop(Start + 300ms);
    const Result result = desk.finished();
    CHECK(result.clip.frames.size() == 2);
    CHECK(result.clip.length() == Hundredths{30});
    CHECK(!result.ended);
}

void placesThePointerInTheArea() {
    const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
        .kind = snip::capture::PointerShape::Kind::Color, .width = 4, .height = 4, .stride = 16, .hotspot = {},
        .bytes = std::vector<std::byte>(64, std::byte{0xFF})});
    Desk desk;
    desk.show(0ms, {Whole}, {.shape = shape, .corner = {1000, 500}, .visible = true});
    desk.show(100ms, {}, {.shape = shape, .corner = {1200, 700}, .visible = true});  // still outside
    desk.show(200ms, {}, {.shape = shape, .corner = {25, 58}, .visible = true});
    desk.recorder.stop(Start + 300ms);
    const Result result = desk.finished();
    CHECK(desk.reads == 1);
    CHECK(result.clip.frames.size() == 2);
    CHECK(!result.clip.frames.front().pointer.shape);
    CHECK(result.clip.frames.back().pointer.left == 5 && result.clip.frames.back().pointer.top == 8);
}

// Whatever it shows there counts as new, also if nothing on the screen has changed.
void goesWithTheAreaWhenThatIsMoved() {
    const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
        .kind = snip::capture::PointerShape::Kind::Color, .width = 4, .height = 4, .stride = 16, .hotspot = {},
        .bytes = std::vector<std::byte>(64, std::byte{0xFF})});
    const Pointer pointer{.shape = shape, .corner = {105, 66}, .visible = true};
    Desk desk;
    desk.show(0ms, {Whole}, pointer);
    desk.wanted = {100, 60, 140, 90};
    desk.follower.moveTo({700, 60, 740, 90});
    desk.follower.moveTo(desk.wanted);  // before anybody has looked
    const auto reads = [&desk](int wanted) {
        for (int i = 0; i < 60000 && desk.reads < wanted; ++i) {
            std::this_thread::sleep_for(1ms);
        }
        return desk.reads.load();
    };
    desk.show(100ms, {}, pointer);
    CHECK(reads(2) == 2);
    desk.show(200ms, {Part}, pointer);  // where it was
    CHECK(desk.reads == 2);
    desk.show(300ms, {desk.wanted}, pointer);
    CHECK(reads(3) == 3);
    desk.recorder.stop(Start + 400ms);
    const Result result = desk.finished();
    CHECK(result.clip.frames.size() == 3 && !result.ended);
    CHECK(!result.clip.frames[0].pointer.shape);
    CHECK(result.clip.frames[1].pointer.shape && result.clip.frames[1].pointer.left == 5 && result.clip.frames[1].pointer.top == 6);
    CHECK(result.clip.frames[0].delay == Hundredths{10} && result.clip.frames[1].delay == Hundredths{20});
}

// Its tip counts, not its corner. Outside of that place it is there again.
void leavesThePointerOutWhereItIsBusyWithTheBar() {
    const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
        .kind = snip::capture::PointerShape::Kind::Color, .width = 4, .height = 4, .stride = 16, .hotspot = {2, 2},
        .bytes = std::vector<std::byte>(64, std::byte{0xFF})});
    Desk desk;
    const auto at = [&](int x, int y) { return Pointer{.shape = shape, .corner = {x, y}, .visible = true}; };
    desk.show(0ms, {Whole}, at(25, 58));
    desk.follower.leaveOutPointerIn({Area.left + 10, Area.top + 10, Area.right, Area.bottom});  // from 30, 60 on the screen
    desk.show(100ms, {}, at(28, 57));  // the tip is a pixel above it
    desk.show(200ms, {}, at(28, 58));
    desk.show(300ms, {}, at(40, 70));  // nothing new in the recording
    desk.show(400ms, {}, at(27, 70));
    desk.follower.leaveOutPointerIn({});
    desk.show(500ms, {}, at(40, 70));
    desk.recorder.stop(Start + 600ms);
    const Result result = desk.finished();
    std::vector<bool> isThere;
    for (const auto& frame : result.clip.frames) {
        isThere.push_back(frame.pointer.shape != nullptr);
    }
    CHECK((isThere == std::vector{true, true, false, true, true}));
}

// The first picture of a screen where nothing moves comes a little late. The GIF starts with it.
void recordsAStillScreen() {
    Desk desk;
    desk.show(80ms, {Whole});
    desk.recorder.stop(Start + 2s);
    const Result result = desk.finished();
    CHECK(result.clip.frames.size() == 1);
    CHECK(result.clip.length() == Hundredths{200});
    const Gif gif = readGif(desk.sink.file);
    CHECK(gif.frames.size() == 1 && gif.frames[0].delay == 200);
    CHECK(sameColors(gif.frames[0].picture, plain(40, 30, 80)));
}

void endsWithTheScreenItBeganOn() {
    for (const Rect& other : {Rect{-1280, -200, 0, 520}, Rect{0, 0, 1920, 1080}}) {
        Desk desk;
        desk.show(0ms, {Whole});
        desk.time = Start + 1s;
        desk.follower.lost(Loss::Screen);
        desk.show(1s + 400ms, {Whole}, {}, other);
        const Result result = desk.finished();
        CHECK(desk.reads == 1);  // nothing of the other one
        CHECK(result.ended == RecordingEnd::ScreenChanged);
        CHECK(result.clip.length() == Hundredths{100});
    }
}

void goesOnAfterAnAdminPrompt() {
    Desk desk;
    desk.show(0ms, {Whole});
    desk.time = Start + 1s;
    desk.follower.lost(Loss::Screen);
    desk.show(3s, {Whole});
    desk.recorder.stop(Start + 4s);
    const Result result = desk.finished();
    CHECK(!result.ended);
    CHECK(result.clip.frames.size() == 2);
    CHECK(result.clip.frames.front().delay == Hundredths{300});
}

// The lock screen can be captured, and can be there before Windows says that the PC is locked.
void neverRecordsTheLockScreen() {
    Desk desk;
    desk.show(0ms, {Whole});
    desk.time = Start + 1s;
    desk.follower.lost(Loss::Screen);
    desk.isLocked = true;
    desk.show(1s + 200ms, {Whole});
    const Result result = desk.finished();
    CHECK(desk.reads == 1);
    CHECK(result.ended == RecordingEnd::Locked);
    CHECK(result.clip.length() == Hundredths{100});

    Desk fromTheStart;
    fromTheStart.isLocked = true;
    fromTheStart.show(0ms, {Whole});
    CHECK(fromTheStart.finished().ended == RecordingEnd::Locked);
    CHECK(fromTheStart.reads == 0 && fromTheStart.sink.file.empty());
}

// The session goes while a picture is being read.
void canGoBeforeTheRecorder() {
    MemorySink sink;
    EncodingThreads threads(2);
    std::promise<void> reading;
    std::promise<void> go;
    Recorder recorder({.store = std::make_shared<PictureStore>(40, 30),
                       .step = Hundredths{5},
                       .redraw = 1ms,
                       .now = [] { return Recorder::Moment{.time = Start}; },
                       .prepareWriting = {}},
                      sink, threads,
                      {.ended = [](RecordingEnd) {},
                       .kept = [](const Clip&, const std::exception_ptr&) {},
                       .written = [](const std::exception_ptr&) {}});
    int reads = 0;
    auto follower = std::make_unique<ScreenFollower>(
        recorder, Part, Screen,
        [&, text = std::vector<int>(1000, 7)](const ScreenPicture&, const Rect& part, Patch& tiles) {
            if (++reads == 1) {
                reading.set_value();
                go.get_future().wait();
            }
            CHECK(part == Part && text.size() == 1000 && text.back() == 7);
            tiles.fill(plain(40, 30, 1));
        },
        [] { return false; });
    const auto show = [&] {
        const Rect whole = Whole;
        follower->take({.picture = std::make_shared<const ScreenPicture>(ScreenPicture{.texture = nullptr, .screen = Screen}),
                        .pictureChanged = true,
                        .changed = std::span(&whole, 1),
                        .pointer = Pointer{}});
    };
    show();
    reading.get_future().wait();
    show();  // read only when the follower is gone
    follower.reset();
    go.set_value();
    while (recorder.effort().frames < 2) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(reads == 2);
}

void endsWhenTheGraphicsChipIsReset() {
    Desk desk;
    desk.show(0ms, {Whole});
    desk.time = Start + 1s;
    desk.follower.lost(Loss::Graphics);
    CHECK(desk.finished().ended == RecordingEnd::Failed);

    // Often the screen is lost first, and then the capture finds out why.
    Desk later;
    later.show(0ms, {Whole});
    later.time = Start + 1s;
    later.follower.lost(Loss::Screen);
    later.time = Start + 1s + 200ms;
    later.follower.lost(Loss::Graphics);
    const Result result = later.finished();
    CHECK(result.ended == RecordingEnd::Failed);
    CHECK(result.clip.frames.size() == 1 && result.clip.length() == Hundredths{120});
}

}  // namespace

int main() {
    movesAreasIntoThePicture();
    readsOnlyWhatConcernsTheArea();
    placesThePointerInTheArea();
    goesWithTheAreaWhenThatIsMoved();
    leavesThePointerOutWhereItIsBusyWithTheBar();
    recordsAStillScreen();
    endsWithTheScreenItBeganOn();
    goesOnAfterAnAdminPrompt();
    neverRecordsTheLockScreen();
    canGoBeforeTheRecorder();
    endsWhenTheGraphicsChipIsReset();
    return checkResult();
}
