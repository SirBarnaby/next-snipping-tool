#pragma once

#include "GifSamples.h"
#include "recorder/Clip.h"
#include "recorder/FrameClock.h"
#include "recorder/editor/SaveDesk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// A recording, files and an app for the tests of the editor. None of them is real.
namespace snip::test {

inline recorder::Clip recorded() {
    recorder::Clip clip;
    clip.store = std::make_shared<recorder::PictureStore>(20, 20);
    for (std::uint32_t i = 0; i < 3; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const recorder::StoredPicture>(clip.store->add(plain(20, 20, i + 1))),
                               .pointer = {},
                               .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = 20, .bottom = 20};
    return clip;
}

inline recorder::Clip withDelay(recorder::Clip clip, int delay) {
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
    class File final : public recorder::editor::NewGif {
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
        void takeBack() noexcept override { isGiven_ = false; }

    private:
        std::shared_ptr<Kept> kept_;
        int number_;
        bool isGiven_ = false;
    };
};

// The app in every mood.
class FakeApp final : public recorder::editor::SaveDesk::App {
public:
    bool isThere() override { return there; }
    bool send(const link::Message& message) override {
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
    std::vector<link::Message> sent;
};

// Work that is to be done later, and a time that goes on only as far as somebody wants it to.
class TestClock {
public:
    using Time = recorder::FrameClock::Time;
    using Work = std::deque<std::function<void()>>;

    [[nodiscard]] std::function<void(std::function<void()>)> later() {
        return [this](std::function<void()> what) {
            const std::scoped_lock lock(mutex_);
            waiting_.push_back(std::move(what));
            changed_.notify_all();
        };
    }
    [[nodiscard]] Work waitForWork() {
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock, std::chrono::seconds(2), [this] { return !waiting_.empty(); });
        return std::exchange(waiting_, {});
    }

    // False if it doesn't hold in 100 seconds of this clock. `goOn` takes the time and returns
    // when it wants to be called again.
    template <typename GoOn, typename Holds>
    [[nodiscard]] bool until(GoOn goOn, Holds holds) {
        const Time end = now + std::chrono::seconds(100);
        bool isStuck = false;
        while (!holds() && !isStuck && now < end) {
            const std::optional<Time> again = goOn(now);
            if (holds()) {
                break;
            }
            Work work;
            if (again) {
                now = std::max(*again, now + std::chrono::milliseconds(1));
                const std::scoped_lock lock(mutex_);
                work.swap(waiting_);
            } else {
                work = waitForWork();
                isStuck = work.empty();
            }
            for (const auto& each : work) {
                each();
            }
        }
        return holds();
    }

    Time now = std::chrono::seconds(100);

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    Work waiting_;
};

}  // namespace snip::test
