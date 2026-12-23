#include "Check.h"
#include "GifSamples.h"
#include "recorder/editor/SaveDesk.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::SaveFailure;
using snip::link::Message;
using snip::recorder::gif::EncodingThreads;
using What = Message::What;
using Task = SaveDesk::Task;
using Time = SaveDesk::Time;

namespace {

Clip recorded() {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(20, 20);
    for (std::uint32_t i = 0; i < 3; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(20, 20, i + 1))),
                               .pointer = {},
                               .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = 20, .bottom = 20};
    return clip;
}

Clip withDelay(Clip clip, int delay) {
    clip.setDelay({.first = 0}, Hundredths{delay});
    return clip;
}

// Files that only have a name, and know what became of them.
struct Files {
    struct Kept {
        std::atomic<int> deleted = 0;
        std::atomic<int> given = 0;
        std::atomic<int> made = 0;
        std::atomic<bool> full = false;
    };
    class File final : public NewGif {
    public:
        File(std::shared_ptr<Kept> kept, int number) : kept_(std::move(kept)), number_(number) {}
        ~File() override { ++(isGiven_ ? kept_->given : kept_->deleted); }
        void append(std::span<const std::byte>) override {
            if (kept_->full) {
                throw std::system_error(std::make_error_code(std::errc::no_space_on_device));
            }
        }
        void replaceStart(std::span<const std::byte>) override {}
        std::wstring close() override { return L"gif " + std::to_wstring(number_); }
        void giveAway() noexcept override { isGiven_ = true; }

    private:
        std::shared_ptr<Kept> kept_;
        int number_;
        bool isGiven_ = false;
    };
};

// The app in every mood.
class FakeApp final : public SaveDesk::App {
public:
    bool isThere() override { return there; }
    bool send(const Message& message) override {
        if (!takes) {
            ++refused;
            return false;
        }
        sent.push_back(message);
        return true;
    }
    void start() override {
        ++started;
        there = startsWell;
    }

    bool there = true;
    bool takes = true;
    bool startsWell = true;
    int started = 0;
    int refused = 0;
    std::vector<Message> sent;
};

struct Desk {
    Desk()
        : gif(clip, 777,
              [this] { return std::make_shared<Files::File>(files, ++files->made); }, threads, [] {}, 1ms),
          desk({.recording = 42,
                .recorded = clip,
                .saved = {.place = L"first.gif", .stamp = 1},
                .later =
                    [this](std::function<void()> what) {
                        const std::scoped_lock lock(mutex);
                        waiting.push_back(std::move(what));
                        changed.notify_all();
                    },
                .tell = [this](const SaveDesk::Outcome& outcome) { told.push_back(outcome); }},
               gif, app) {}

    // Lets the clock go on until something holds.
    template <typename Holds>
    bool until(Holds holds, Time longest = 100s) {
        const Time end = now + longest;
        while (!holds()) {
            std::deque<std::function<void()>> next;
            {
                std::unique_lock lock(mutex);
                next.swap(waiting);
            }
            for (const auto& each : next) {
                each();
            }
            const std::optional<Time> again = desk.goOn(now);
            if (holds()) {
                break;
            }
            if (now >= end) {
                return false;
            }
            if (again) {
                now = std::max(*again, now + 1ms);
            } else {
                std::unique_lock lock(mutex);
                if (!changed.wait_for(lock, 2s, [this] { return !waiting.empty(); })) {
                    return false;
                }
            }
        }
        return true;
    }
    bool untilSent(std::size_t count) {
        return until([&] { return app.sent.size() >= count; });
    }
    bool untilTold(std::size_t count) {
        return until([&] { return told.size() >= count; });
    }
    void answer(What what, const std::wstring& place = {}, SaveFailure why = {}) {
        desk.hear({.what = what, .recording = 42, .why = why, .saved = {.place = place, .stamp = 7}}, now);
    }

    Clip clip = recorded();
    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    EncodingThreads threads{2};
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void()>> waiting;
    FakeApp app;
    std::vector<SaveDesk::Outcome> told;
    Time now = 100s;
    FinishedGif gif;
    SaveDesk desk;
};

void savesThroughTheApp() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited, desk.now);
    desk.desk.ask(Task::Save, edited, desk.now);  // pressed twice
    CHECK(desk.untilSent(1) && desk.told.empty() && desk.desk.isBusy());
    CHECK((desk.app.sent[0] == Message{.what = What::SaveGif, .recording = 42, .file = L"gif 1",
                                       .saved = {.place = L"first.gif", .stamp = 1}}));
    CHECK(desk.files->given == 1 || desk.files->deleted == 0);
    desk.desk.hear({.what = What::GifSaved, .recording = 7}, desk.now);  // another recording
    CHECK(desk.told.empty());
    desk.answer(What::GifSaved, L"moved.gif");
    CHECK(desk.told.size() == 1 && desk.told[0].isDone && desk.told[0].clip == edited && !desk.desk.isBusy());

    // The next time it says where the app has put it, and an unchanged one isn't saved again.
    desk.desk.ask(Task::Save, edited, desk.now);
    CHECK(desk.told.size() == 2 && desk.told[1].isDone && desk.app.sent.size() == 1);
    desk.desk.ask(Task::Save, desk.clip, desk.now);  // everything undone, but the edited one is in its place
    CHECK(desk.untilSent(2) && desk.app.sent[1].saved.place == L"moved.gif" && desk.app.sent[1].saved.stamp == 7);
    CHECK(desk.app.sent[1].file == L"gif 2");
}

void copiesWhatTheAppHas() {
    Desk desk;
    desk.desk.ask(Task::Copy, desk.clip, desk.now);
    CHECK(desk.untilSent(1));
    CHECK(desk.app.sent[0].what == What::CopyGif && desk.app.sent[0].file.empty() && desk.files->made == 0);
    desk.answer(What::GifCopied);
    CHECK(desk.told.size() == 1 && desk.told[0].isDone && desk.told[0].task == Task::Copy);

    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited, desk.now);
    desk.desk.ask(Task::Copy, edited, desk.now);  // right after it
    CHECK(desk.untilSent(2) && desk.app.sent[1].what == What::SaveGif);
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.untilSent(3) && desk.app.sent[2].what == What::CopyGif && desk.app.sent[2].file.empty());
    desk.answer(What::GifCopied);
    CHECK(desk.told.size() == 3 && desk.files->made == 1);
}

void saysWhyItWasNotSaved() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited, desk.now);
    CHECK(desk.untilSent(1));
    desk.answer(What::GifNotSaved, {}, SaveFailure::FileInUse);
    CHECK(desk.told.size() == 1 && !desk.told[0].isDone && desk.told[0].why == SaveFailure::FileInUse);
    CHECK(!desk.desk.isBusy());
    // The app tries again by itself. When it works, the clip is saved after all.
    desk.answer(What::GifSaved, L"later.gif");
    CHECK(desk.told.size() == 2 && desk.told[1].isDone && desk.told[1].clip == edited);
    desk.answer(What::GifSaved, L"later.gif");
    CHECK(desk.told.size() == 2);

    desk.files->full = true;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 10), desk.now);
    CHECK(desk.untilTold(3) && !desk.told[2].isDone && desk.told[2].why == SaveFailure::DiskFull);
    CHECK(desk.app.sent.size() == 1);
}

void startsTheAppIfItIsGone() {
    Desk desk;
    desk.app.there = false;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
    CHECK(desk.untilSent(1) && desk.app.started == 1);
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.told.size() == 1 && desk.told[0].isDone);

    Desk without;
    without.app.there = without.app.startsWell = false;
    const Time start = without.now;
    without.desk.ask(Task::Save, withDelay(without.clip, 9), without.now);
    CHECK(without.untilTold(1) && !without.told[0].isDone && !without.told[0].why);
    CHECK(without.now - start >= 10s && without.now - start < 12s && without.app.started == 1);
    CHECK(without.files->given == 0);  // it is still ours
}

void leavesItForTheNextStart() {
    Desk desk;
    desk.app.there = desk.app.startsWell = false;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
    desk.desk.ask(Task::Copy, withDelay(desk.clip, 10), desk.now);
    desk.desk.keepWhatIsLeft();  // the window was closed
    CHECK(desk.untilTold(2) && !desk.told[0].isDone && !desk.told[1].isDone);
    // The thread that wrote them can hold on to them a little longer.
    for (int i = 0; i < 2000 && desk.files->given + desk.files->deleted < 2; ++i) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(desk.files->given == 1 && desk.files->deleted >= 1);
}

void givesUpOnAnAppThatRefuses() {
    Desk desk;
    desk.app.takes = false;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
    CHECK(desk.untilTold(1) && !desk.told[0].isDone && desk.app.refused == 3 && desk.app.started == 0);
    CHECK(desk.files->given == 0);
    desk.app.takes = true;  // the next try is a new one
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
    CHECK(desk.untilSent(1));
}

void givesUpOnAnAppThatNeverAnswers() {
    Desk desk;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
    CHECK(desk.untilSent(1));
    const Time sent = desk.now;
    CHECK(desk.untilTold(1) && !desk.told[0].isDone && desk.now - sent >= 60s);

    desk.desk.ask(Task::Save, withDelay(desk.clip, 10), desk.now);
    CHECK(desk.untilSent(2));
    const Time again = desk.now;
    desk.app.there = false;  // it dies after it has taken the file
    CHECK(desk.untilTold(2) && !desk.told[1].isDone && desk.now - again < 1s);
    CHECK(desk.app.started == 0);
}

void doesOneAfterTheOther() {
    Desk desk;
    for (int delay = 10; delay < 14; ++delay) {
        desk.desk.ask(Task::Save, withDelay(desk.clip, delay), desk.now);
    }
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(desk.untilSent(i + 1) && desk.app.sent.size() == i + 1);
        desk.answer(What::GifSaved, L"a.gif");
        CHECK(desk.told.size() == i + 1 && desk.told[i].clip == withDelay(desk.clip, 10 + static_cast<int>(i)));
    }
    CHECK(!desk.desk.isBusy());
}

void canGoWhileAGifIsWritten() {
    for (int round = 0; round < 30; ++round) {
        std::deque<std::function<void()>> left;
        {
            Desk desk;
            desk.desk.ask(Task::Save, withDelay(desk.clip, 9), desk.now);
            if (round % 2 == 0) {
                std::unique_lock lock(desk.mutex);
                desk.changed.wait_for(lock, 2s, [&] { return !desk.waiting.empty(); });
                left.swap(desk.waiting);
            }
        }
        for (const auto& each : left) {
            each();  // comes when the desk is gone
        }
    }
}

}  // namespace

int main() {
    savesThroughTheApp();
    copiesWhatTheAppHas();
    saysWhyItWasNotSaved();
    startsTheAppIfItIsGone();
    leavesItForTheNextStart();
    givesUpOnAnAppThatRefuses();
    givesUpOnAnAppThatNeverAnswers();
    doesOneAfterTheOther();
    canGoWhileAGifIsWritten();
    return checkResult();
}
