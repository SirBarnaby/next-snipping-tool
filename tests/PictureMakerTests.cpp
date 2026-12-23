#include "Check.h"
#include "EditorSamples.h"
#include "recorder/editor/PictureMaker.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Image;
using Look = PictureMaker::Look;
using Wanted = PictureMaker::Wanted;

namespace {

// Counts the pictures and can wait for them.
class Counter {
public:
    void add() {
        const std::scoped_lock lock(mutex_);
        ++count_;
        changed_.notify_all();
    }
    [[nodiscard]] bool reaches(int count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return count_ >= count; });
    }
    [[nodiscard]] int count() {
        const std::scoped_lock lock(mutex_);
        return count_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    int count_ = 0;
};

// Frame i is plain i + 1, with a dot of the same color in all of them.
Clip dotted(std::uint32_t frames) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(100, 60);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const Image picture = paint(100, 60, [i](auto x, auto y) { return x < 20 && y < 20 ? 0xFF0000 : i + 1; });
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(picture)),
                               .pointer = {},
                               .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = 100, .bottom = 60};
    return clip;
}

Look lookOf(const Clip& clip, Extent size) { return {.store = clip.store, .view = clip.view, .size = size}; }

std::vector<Wanted> all(const Clip& clip) {
    std::vector<Wanted> wanted;
    for (const ClipFrame& frame : clip.frames) {
        wanted.push_back({.frame = frame, .before = std::nullopt});
    }
    return wanted;
}

void makesWhatIsWanted() {
    const Clip clip = dotted(3);
    Counter counter;
    PictureMaker maker(10, [&] { counter.add(); });
    CHECK(!maker.latest());
    maker.want(lookOf(clip, {100, 60}), all(clip));
    CHECK(counter.reaches(3));
    const auto second = maker.find({.frame = clip.frames[1], .before = std::nullopt});
    CHECK(second && colorAt(*second, 50, 50) == 2 && colorAt(*second, 5, 5) == 0xFF0000);
    CHECK(second && second->pixels()[3] == std::byte{0xFF});
    CHECK(maker.latest() == maker.find({.frame = clip.frames[0], .before = std::nullopt}));  // the first one wanted

    maker.want(lookOf(clip, {100, 60}), {{.frame = clip.frames[1], .before = std::nullopt}});
    CHECK(maker.latest() == second && counter.count() == 3);  // it was made before

    ClipFrame longer = clip.frames[1];
    longer.delay = Hundredths{90};
    CHECK(maker.find({.frame = longer, .before = std::nullopt}) == second);
    maker.want(lookOf(clip, {100, 60}), all(clip));  // nothing new
    maker.want(lookOf(clip, {50, 30}), all(clip));
    CHECK(!maker.find({.frame = clip.frames[1], .before = std::nullopt}) || counter.count() > 3);
    CHECK(counter.reaches(6));
    const auto smaller = maker.find({.frame = clip.frames[1], .before = std::nullopt});
    CHECK(smaller && smaller->width() == 50 && smaller->height() == 30 && colorAt(*smaller, 30, 25) == 2);
}

void marksWhatStaysTheSame() {
    const Clip clip = dotted(2);
    Counter counter;
    PictureMaker maker(10, [&] { counter.add(); });
    const Wanted compared{.frame = clip.frames[1], .before = clip.frames[0]};
    maker.want(lookOf(clip, {100, 60}), {compared, {.frame = clip.frames[1], .before = std::nullopt}});
    CHECK(counter.reaches(2));
    const auto picture = maker.find(compared);
    CHECK(picture && colorAt(*picture, 5, 5) == PictureMaker::Unchanged && colorAt(*picture, 50, 50) == 2);
    const auto plainOne = maker.find({.frame = clip.frames[1], .before = std::nullopt});
    CHECK(plainOne && colorAt(*plainOne, 5, 5) == 0xFF0000);
}

// One step on and back again, before the thread has made the other one.
void staysWithWhatIsWanted() {
    const Clip clip = dotted(2);
    Counter counter;
    PictureMaker maker(10, [&] { counter.add(); });
    const auto wanted = all(clip);
    for (int round = 0; round < 200; ++round) {
        const Look look = lookOf(clip, {100 - static_cast<std::uint32_t>(round) % 50, 60});  // so nothing is made yet
        const int before = counter.count();
        maker.want(look, {wanted[0]});
        CHECK(counter.reaches(before + 1));
        const auto first = maker.latest();
        maker.want(look, {wanted[1]});
        maker.want(look, {wanted[0]});
        std::this_thread::sleep_for(std::chrono::microseconds(round * 5));
        CHECK(maker.latest() == first);
    }
}

void forgetsTheOldestPictures() {
    const Clip clip = dotted(12);
    Counter counter;
    PictureMaker maker(4, [&] { counter.add(); });
    const auto wanted = all(clip);
    for (int i = 0; i < 12; ++i) {
        maker.want(lookOf(clip, {10, 6}), {wanted[static_cast<std::size_t>(i)]});
        CHECK(counter.reaches(i + 1));
    }
    CHECK(!maker.find(wanted[0]) && !maker.find(wanted[7]) && maker.find(wanted[8]) && maker.find(wanted[11]));
    maker.want(lookOf(clip, {10, 6}), {wanted[8]});  // is there already
    maker.want(lookOf(clip, {10, 6}), {wanted[0]});
    CHECK(counter.reaches(13) && maker.find(wanted[8]) && !maker.find(wanted[9]));
    // More than it usually keeps, but all of them show.
    maker.want(lookOf(clip, {10, 6}), wanted);
    CHECK(counter.reaches(21) && counter.count() == 21);
    for (const Wanted& each : wanted) {
        CHECK(maker.find(each) != nullptr);
    }
}

// As when somebody scrolls fast: nearly all of it isn't wanted any more when its turn comes.
void leavesOutWhatIsGoneAgain() {
    const Clip clip = dotted(40);
    Counter counter;
    PictureMaker maker(100, [&] { counter.add(); std::this_thread::sleep_for(5ms); });
    const auto wanted = all(clip);
    for (std::size_t i = 0; i + 10 <= wanted.size(); ++i) {
        maker.want(lookOf(clip, {10, 6}), {wanted.begin() + static_cast<std::ptrdiff_t>(i),
                                           wanted.begin() + static_cast<std::ptrdiff_t>(i) + 10});
    }
    const auto lastThere = [&] {
        for (int i = 0; i < 1000 && !maker.find(wanted.back()); ++i) {
            std::this_thread::sleep_for(5ms);
        }
        return maker.find(wanted.back()) != nullptr;
    };
    CHECK(lastThere() && counter.count() < 25);
}

void canGoAtAnyTime() {
    const Clip clip = dotted(30);
    for (int round = 0; round < 50; ++round) {
        PictureMaker maker(10, [] {});
        maker.want(lookOf(clip, {90, 50}), all(clip));
        std::this_thread::sleep_for(std::chrono::microseconds(round * 40));
    }
}

}  // namespace

int main() {
    makesWhatIsWanted();
    marksWhatStaysTheSame();
    staysWithWhatIsWanted();
    forgetsTheOldestPictures();
    leavesOutWhatIsGoneAgain();
    canGoAtAnyTime();
    return checkResult();
}
