#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/editor/FinishedGif.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using snip::recorder::editor::FinishedGif;
using snip::recorder::editor::NewGif;
using snip::recorder::gif::EncodingThreads;

namespace {

constexpr std::uint64_t RecordedBytes = 777;

Clip recorded(std::uint32_t frames) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(40, 30);
    for (std::uint32_t i = 0; i < frames; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(40, 30, i + 1))),
                               .pointer = {},
                               .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = 40, .bottom = 30};
    return clip;
}

Clip withDelay(Clip clip, int delay) {
    clip.setDelay({.first = 0}, Hundredths{delay});
    return clip;
}

// A file that can be slow or fail, and counts how many there are.
struct Files {
    class File final : public NewGif {
    public:
        explicit File(Files& all) : all_(all) { ++all_.alive; }
        ~File() override { --all_.alive; }
        void append(std::span<const std::byte> bytes) override {
            if (all_.fails) {
                throw std::runtime_error("full");
            }
            std::this_thread::sleep_for(all_.slowness.load());
            memory.append(bytes);
        }
        void replaceStart(std::span<const std::byte> bytes) override { memory.replaceStart(bytes); }
        std::wstring close() override { return L"somewhere"; }
        void giveAway() noexcept override {}
        void takeBack() noexcept override {}

        MemorySink memory;

    private:
        Files& all_;
    };

    [[nodiscard]] FinishedGif::NewFile maker() {
        return [this] {
            ++made;
            return std::make_shared<File>(*this);
        };
    }

    std::atomic<int> made = 0;
    std::atomic<int> alive = 0;
    std::atomic<bool> fails = false;
    std::atomic<std::chrono::milliseconds> slowness = 0ms;
};

struct Desk {
    explicit Desk(Clip start, std::chrono::milliseconds wait = 20ms)
        : clip(std::move(start)), gif(clip, RecordedBytes, files.maker(), threads, [this] { ++changes; }, wait) {}

    void waitForSize() {
        for (int i = 0; i < 5000 && gif.size().isOld; ++i) {
            std::this_thread::sleep_for(1ms);
        }
        CHECK(!gif.size().isOld);
    }
    [[nodiscard]] std::future<FinishedGif::Result> request() {
        auto promise = std::make_shared<std::promise<FinishedGif::Result>>();
        auto result = promise->get_future();
        gif.whenFinished(latest, [promise](const FinishedGif::Result& finished) { promise->set_value(finished); });
        return result;
    }

    void follow(const Clip& next) {
        latest = next;
        gif.follow(next);
    }

    Clip clip;
    Clip latest = clip;
    Files files;
    EncodingThreads threads{2};
    std::atomic<int> changes = 0;
    FinishedGif gif;
};

Gif read(const FinishedGif::Result& result) {
    return readGif(dynamic_cast<const Files::File&>(*result.file).memory.file);
}

void writesNothingUntilSomethingChanges() {
    Desk desk(recorded(4));
    std::this_thread::sleep_for(60ms);
    CHECK(desk.files.made == 0);
    CHECK(desk.gif.size().bytes == RecordedBytes && !desk.gif.size().isOld);
    const auto same = desk.request().get();
    CHECK(!same.file && !same.failure && same.bytes == RecordedBytes);

    desk.follow(withDelay(desk.clip, 9));
    CHECK(desk.gif.size().isOld && desk.gif.size().bytes == RecordedBytes);
    desk.waitForSize();
    CHECK(desk.files.made == 1 && desk.gif.size().bytes != RecordedBytes);
    const auto changed = desk.request().get();
    CHECK(read(changed).frames.at(0).delay == 9 && changed.bytes == desk.gif.size().bytes);
    // What each frame takes, and what is left is only what every GIF begins and ends with.
    const auto known = desk.gif.known();
    CHECK(known->clip == desk.latest && known->written.palette && known->written.frameBytes.size() == 4);
    const auto sum = std::accumulate(known->written.frameBytes.begin(), known->written.frameBytes.end(), std::uint64_t{0});
    CHECK(sum < changed.bytes && sum + 13 + 768 + 30 >= changed.bytes);
    CHECK(desk.files.made == 1);  // that was the same file
    CHECK(read(desk.request().get()).frames.at(0).delay == 9);
    CHECK(desk.files.made == 2);  // the first one belongs to who asked for it
    CHECK(!desk.gif.size().isOld);

    desk.follow(desk.clip);  // everything undone
    CHECK(desk.gif.known()->clip == desk.clip);
    CHECK(desk.gif.size().bytes == RecordedBytes && !desk.gif.size().isOld);
    CHECK(!desk.request().get().file);
    CHECK(desk.files.made == 2);
    desk.gif.recordedIsReplaced();  // the edited one was saved over it
    CHECK(desk.gif.size().bytes == RecordedBytes && !desk.gif.size().isOld);
    CHECK(read(desk.request().get()).frames.at(0).delay == 4);
}

void waitsForAMomentOfRest() {
    Desk desk(recorded(4), 100ms);
    for (int delay = 10; delay < 40; ++delay) {
        desk.follow(withDelay(desk.clip, delay));
        std::this_thread::sleep_for(1ms);
    }
    desk.waitForSize();
    CHECK(desk.files.made <= 3);  // one, if this thread was never held up for long
    CHECK(read(desk.request().get()).frames.at(0).delay == 39);
}

void leavesAnOldOneUnfinished() {
    Desk desk(recorded(60), 1ms);
    desk.files.slowness = 10ms;  // more than half a second for all of it
    desk.follow(withDelay(desk.clip, 10));
    while (desk.files.made == 0) {
        std::this_thread::sleep_for(1ms);
    }
    desk.files.slowness = 0ms;
    desk.follow(withDelay(desk.clip, 11));
    desk.waitForSize();
    CHECK(desk.files.made == 2);
    CHECK(read(desk.request().get()).frames.at(0).delay == 11);
    CHECK(desk.files.alive == 0);  // the unfinished one is gone, and so is what nobody kept
}

// What is saved is the clip at that moment. Editing goes on meanwhile.
void finishesWhatIsToBeSaved() {
    Desk desk(recorded(30), 1ms);
    desk.files.slowness = 3ms;
    desk.follow(withDelay(desk.clip, 10));
    auto first = desk.request();
    auto again = desk.request();
    for (int delay = 11; delay < 20; ++delay) {
        desk.follow(withDelay(desk.clip, delay));
        std::this_thread::sleep_for(4ms);
    }
    auto second = desk.request();
    desk.follow(withDelay(desk.clip, 50));
    CHECK(read(first.get()).frames.at(0).delay == 10);
    CHECK(read(again.get()).frames.at(0).delay == 10);
    CHECK(read(second.get()).frames.at(0).delay == 19);
    desk.waitForSize();
    CHECK(read(desk.request().get()).frames.at(0).delay == 50);
}

void saysWhenItFails() {
    Desk desk(recorded(3), 1ms);
    desk.files.fails = true;
    desk.follow(withDelay(desk.clip, 10));
    CHECK(desk.request().get().failure != nullptr);
    CHECK(desk.gif.size().isOld && desk.gif.size().bytes == RecordedBytes);
    std::this_thread::sleep_for(30ms);
    CHECK(desk.files.made <= 2);  // not over and over
    desk.files.fails = false;     // there is room again
    const auto result = desk.request().get();
    CHECK(!result.failure && read(result).frames.at(0).delay == 10);
    CHECK(!desk.gif.size().isOld);
}

void canGoAnyTime() {
    for (int round = 0; round < 40; ++round) {
        std::atomic<int> told = 0;
        Files files;
        {
            EncodingThreads threads(2);
            const Clip clip = recorded(20);
            FinishedGif gif(clip, RecordedBytes, files.maker(), threads, [] {}, 1ms);
            files.slowness = 2ms;
            gif.follow(withDelay(clip, 10));
            if (round % 2 == 0) {
                gif.whenFinished(withDelay(clip, 10), [&](const FinishedGif::Result&) { ++told; });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(round % 5));
        }
        const int before = told;
        CHECK(files.alive == 0);
        std::this_thread::sleep_for(1ms);
        CHECK(told == before);
    }
}

}  // namespace

int main() {
    writesNothingUntilSomethingChanges();
    waitsForAMomentOfRest();
    leavesAnOldOneUnfinished();
    finishesWhatIsToBeSaved();
    saysWhenItFails();
    canGoAnyTime();
    return checkResult();
}
