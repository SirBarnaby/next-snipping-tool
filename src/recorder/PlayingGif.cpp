#include "recorder/PlayingGif.h"

#include "recorder/gif/GifFrames.h"

#include <windows.h>

#include <objbase.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <numeric>
#include <utility>

namespace snip::recorder {

PlayingGif::PlayingGif(std::filesystem::path file, Show show, bool isPaused)
    : file_(std::move(file)),
      show_(std::move(show)),
      isPaused_(isPaused),
      changed_(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
      // The usual timers are up to 16 ms late, which is most of what a frame lasts at 50 a second.
      timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {
    if (!changed_ || !timer_) {
        throwLastError("a timer for a GIF");
    }
    thread_ = std::thread([this] { play(); });
}

PlayingGif::~PlayingGif() {
    isOver_ = true;
    SetEvent(changed_.get());
    thread_.join();
}

void PlayingGif::setPaused(bool paused) noexcept {
    isPaused_ = paused;
    SetEvent(changed_.get());
}

void PlayingGif::play() noexcept {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return;
    }
    try {
        gif::GifFrames frames(file_);
        const std::size_t count = frames.delays().size();
        length_ = std::accumulate(frames.delays().begin(), frames.delays().end(), Hundredths{0}).count();
        Time due = now();
        bool isFirst = true;
        for (std::size_t frame = 0; !isOver_; frame = (frame + 1) % count) {
            // Read before its time comes, so that it isn't late.
            const Image& picture = frames.picture(frame);
            const auto shown = spare();
            if (shown) {
                *shown = picture;
            }
            if (!std::exchange(isFirst, false) && !waitUntil(due)) {
                break;
            }
            if (shown) {
                show_(shown);
            }
            if (count == 1) {
                break;
            }
            // A PC that is too slow for it plays it slower, and leaves nothing out.
            due = std::max<Time>(due + frames.delays()[frame], now());
        }
    } catch (const std::exception&) {
        // Whoever shows it has a still picture of it, and that stays.
    }
    CoUninitialize();
}

// False if it is over before. While it is paused no time passes.
bool PlayingGif::waitUntil(Time& due) const {
    while (!isOver_) {
        if (isPaused_) {
            const Time since = now();
            WaitForSingleObject(changed_.get(), INFINITE);
            due += now() - since;
            continue;
        }
        const Time left = due - now();
        if (left <= Time{0}) {
            return true;
        }
        LARGE_INTEGER wait;
        wait.QuadPart = -std::max<LONGLONG>(left.count() / 100, 1);  // from now on, in units of 100 ns
        SetWaitableTimer(timer_.get(), &wait, 0, nullptr, nullptr, FALSE);
        const std::array<HANDLE, 2> either{changed_.get(), timer_.get()};
        WaitForMultipleObjects(static_cast<DWORD>(either.size()), either.data(), FALSE, INFINITE);
    }
    return false;
}

// One that nobody looks at any more. Null if all are still in use, so that a program that hangs
// doesn't gather pictures without end.
std::shared_ptr<Image> PlayingGif::spare() {
    for (auto& picture : pictures_) {
        if (!picture) {
            picture = std::make_shared<Image>();
        }
        if (picture.use_count() == 1) {
            std::atomic_thread_fence(std::memory_order_acquire);  // after whoever had it
            return picture;
        }
    }
    return nullptr;
}

}  // namespace snip::recorder
