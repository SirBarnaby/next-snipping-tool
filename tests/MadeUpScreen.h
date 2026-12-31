#pragma once

#include "Check.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "capture/ScreenCapture.h"
#include "recorder/RecordingSession.h"
#include "win/Clock.h"

#include <atomic>
#include <chrono>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace snip::test {

using namespace std::chrono_literals;

// A screen that has one color at a time.
class MadeUpScreen {
public:
    // Left of the first screen and a little higher, where a forgotten shift shows.
    static constexpr Rect Whole{-1920, -200, 0, 880};
    static constexpr Rect Area{-1900, -150, -1860, -120};  // 40 by 30
    static constexpr DWORD OneFrame = 60;

    [[nodiscard]] recorder::ScreenSource source() {
        return {.screen = {.name = L"made up", .area = where, .redraw = 1ms, .turn = {}, .adapter = {}, .output = {}},
                .follow = [this](capture::Follower& follower) -> std::shared_ptr<void> {
                    const std::lock_guard lock(mutex_);
                    follower_ = &follower;
                    return {this, [](MadeUpScreen* self) {
                                const std::lock_guard leaving(self->mutex_);
                                self->follower_ = nullptr;
                            }};
                },
                .read = [this](const capture::ScreenPicture& picture, const Rect&, recorder::Patch& tiles) {
                    ++asked_;
                    const std::lock_guard waitsWhileHeld(reading_);
                    const std::lock_guard lock(mutex_);
                    tiles.fill(plain(40, 30, colors_.at(picture.appeared)));
                },
                .isLocked = [] { return false; },
                .isThere = [this] { return isThere; }};
    }

    // Each stays until the recorder has asked for it, because on a busy PC the next one would take
    // its place. With a time, that isn't sure to happen, and no longer than this is waited for it.
    void show(std::initializer_list<Rgb> colors, std::optional<DWORD> longestMs = std::nullopt) {
        for (const Rgb color : colors) {
            const int before = asked_;
            const bool isWatched = isFollowed();
            {
                const std::lock_guard lock(mutex_);
                const Time time = now();
                colors_[time] = color;
                if (follower_) {
                    const auto picture = std::make_shared<const capture::ScreenPicture>(
                        capture::ScreenPicture{.texture = nullptr, .screen = where, .appeared = time});
                    const std::vector<Rect> changed{picture->whole()};
                    follower_->take({.picture = picture, .pictureChanged = true, .changed = changed, .pointer = {}});
                }
            }
            Sleep(OneFrame);
            constexpr DWORD ForAnyBuild = 120'000;
            const bool wasRead = waitFor([&] { return !isWatched || asked_ > before; }, sleepBriefly, longestMs.value_or(ForAnyBuild));
            CHECK(wasRead || longestMs);
        }
    }
    // Nobody can read a picture as long as this exists, so no GIF gets finished.
    [[nodiscard]] std::unique_lock<std::mutex> hold() { return std::unique_lock(reading_); }
    [[nodiscard]] bool isFollowed() {
        const std::lock_guard lock(mutex_);
        return follower_ != nullptr;
    }

    Rect where = Whole;
    bool isThere = true;

private:
    std::atomic<int> asked_ = 0;
    std::mutex reading_;
    std::mutex mutex_;
    capture::Follower* follower_ = nullptr;
    std::map<Time, Rgb> colors_;
};

}  // namespace snip::test
