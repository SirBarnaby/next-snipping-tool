#include "capture/ScreenCapture.h"

#include "capture/Duplication.h"
#include "capture/GdiPicture.h"

#include <windows.h>
#include <timeapi.h>

#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace snip::capture {

using namespace std::chrono_literals;

namespace {

// Windows rounds short waits up to 16 ms unless a program asks for better. Only while someone
// follows, since it costs power.
class FineWaits {
public:
    FineWaits() noexcept { timeBeginPeriod(1); }
    ~FineWaits() { timeEndPeriod(1); }
    FineWaits(const FineWaits&) = delete;
    FineWaits& operator=(const FineWaits&) = delete;
};

HRESULT codeOf(const std::exception& error) {
    const auto* const system = dynamic_cast<const std::system_error*>(&error);
    return system ? system->code().value() : E_FAIL;
}

Loss lossOf(HRESULT code, const graphics::Device& device) {
    const bool reset = code == DXGI_ERROR_DEVICE_REMOVED || code == DXGI_ERROR_DEVICE_RESET ||
                       FAILED(device.device->GetDeviceRemovedReason());
    return reset ? Loss::Graphics : Loss::Screen;
}

}  // namespace

ScreenCapture::ScreenCapture(graphics::Device device, Screen screen)
    : device_(std::move(device)), screen_(std::move(screen)) {
    thread_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

ScreenCapture::Following ScreenCapture::follow(Follower& follower) {
    const std::scoped_lock lock(mutex_);
    Entry& entry = followers_.emplace_back(Entry{.follower = &follower, .due = now()});
    entry.changed.add(wholeScreen());
    followersChanged_ = true;
    changed_.notify_all();
    return {this, &entry};
}

void ScreenCapture::leave(const Entry* entry) noexcept {
    const std::scoped_lock lock(mutex_);
    followers_.remove_if([entry](const Entry& known) { return &known == entry; });
    followersChanged_ = true;
    changed_.notify_all();
}

Screen ScreenCapture::screen() const {
    const std::scoped_lock lock(mutex_);
    return screen_;
}

void ScreenCapture::run(const std::stop_token& stop) {
    Time retry = FirstRetry;
    bool wasLost = false;
    for (;;) {
        {
            std::unique_lock lock(mutex_);
            latest_.reset();
            pictures_.clear();
            changed_.wait(lock, stop, [this] { return !followers_.empty(); });
        }
        if (stop.stop_requested()) {
            return;
        }
        try {
            if (std::exchange(wasLost, false)) {
                lookAtScreenAgain();
            }
            const FineWaits fineWaits;
            Duplication duplication(device_, screen_);
            retry = FirstRetry;
            capture(duplication, stop);
        } catch (const std::exception& error) {
            wasLost = true;
            const HRESULT code = codeOf(error);
            tellLost(lossOf(code, device_));
            std::unique_lock lock(mutex_);
            // Someone new shouldn't have to wait for a try that was put off long ago.
            const bool someoneNew = changed_.wait_for(lock, stop, retry, [this] { return followersChanged_; });
            retry = someoneNew ? FirstRetry : nextRetry(retry, code == E_ACCESSDENIED);
        }
    }
}

void ScreenCapture::lookAtScreenAgain() {
    for (Screen& found : findScreens()) {
        if (found.name == screen_.name) {
            const std::scoped_lock lock(mutex_);
            screen_ = std::move(found);
            return;
        }
    }
}

void ScreenCapture::capture(Duplication& duplication, const std::stop_token& stop) {
    // The first picture takes a redraw or two, which is time to make a place for it.
    if (screen_.turn != Turn::None && !turner_) {
        turner_.emplace(device_);
    }
    (void)freePicture();
    // If none comes at all, GDI is asked, so that a snip never waits for something to move. Not
    // too early, because GDI takes longer than the slowest pictures do.
    const Time patience = now() + std::max<Time>(2 * screen_.redraw, 50ms);
    const Rect whole = wholeScreen();
    bool changesKnown = false;  // from the second picture of the duplication on

    while (waitForLook(stop)) {
        if (const auto loan = duplication.next()) {
            if (loan->pointerChanged) {
                const std::scoped_lock lock(mutex_);
                pointer_ = duplication.pointer();
                std::ranges::for_each(followers_, [](Entry& entry) { entry.pointerChanged = true; });
            }
            if (loan->picture) {
                auto picture = freePicture();
                if (screen_.turn == Turn::None) {
                    device_.context->CopyResource(picture->texture.Get(), loan->picture.Get());
                } else {
                    turner_->turn(loan->picture.Get(), screen_.turn, picture->texture.Get());
                }
                picture->appeared = loan->appeared;
                const bool saysWhere = changesKnown && !loan->changed.empty();
                keep(std::move(picture), saysWhere ? std::span<const Rect>(loan->changed) : std::span(&whole, 1));
                changesKnown = true;
            }
        }
        if (!latest_ && now() >= patience) {
            const Time asked = now();
            const Image image = readWithGdi(screen_.area);
            auto picture = freePicture();
            device_.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, image.pixels().data(),
                                               static_cast<UINT>(image.stride()), 0);
            picture->appeared = asked;
            keep(std::move(picture), std::span(&whole, 1));
        }
        const std::scoped_lock lock(mutex_);
        std::ranges::for_each(followers_, [](Entry& entry) { entry.looked = true; });
    }
}

bool ScreenCapture::waitForLook(const std::stop_token& stop) {
    std::unique_lock lock(mutex_);
    // Someone waits for the first picture, so each millisecond counts. Later it is enough to see
    // each picture early in its redraw.
    const Time step = latest_ ? std::clamp<Time>(screen_.redraw / 4, 1ms, 3ms) : Time(1ms);
    for (bool waited = false;; waited = true) {
        followersChanged_ = false;
        bool someoneNew = false;
        bool someoneLooks = false;
        Time nextDue = Time::max();
        for (Entry& entry : followers_) {
            if (latest_ && entry.looked && (entry.pictureChanged || entry.pointerChanged) && entry.due <= now()) {
                handTo(entry);
            }
            someoneNew = someoneNew || !entry.looked;
            if (entry.due <= now()) {
                someoneLooks = true;
            } else {
                nextDue = std::min(nextDue, entry.due);
            }
        }
        if (stop.stop_requested() || followers_.empty()) {
            return false;
        }
        if (someoneNew || (someoneLooks && waited)) {
            return true;
        }
        // Until someone is due, Windows puts all changes together by itself.
        const Time wait = someoneLooks ? step : std::max<Time>(nextDue - now(), 0ms);
        changed_.wait_for(lock, stop, wait, [this] { return followersChanged_; });
    }
}

void ScreenCapture::handTo(Entry& entry) {
    entry.follower->take({.picture = latest_,
                          .pictureChanged = entry.pictureChanged,
                          .changed = entry.changed.areas(),
                          .pointer = pointer_});
    entry.pictureChanged = false;
    entry.pointerChanged = false;
    entry.changed.clear();
    entry.due = entry.follower->nextLook(now());
    entry.lostTold.reset();
}

void ScreenCapture::keep(std::shared_ptr<const ScreenPicture> picture, std::span<const Rect> changed) {
    const std::scoped_lock lock(mutex_);
    latest_ = std::move(picture);
    for (Entry& entry : followers_) {
        entry.pictureChanged = true;
        entry.changed.add(changed);
    }
}

void ScreenCapture::tellLost(Loss loss) {
    const std::scoped_lock lock(mutex_);
    followersChanged_ = false;
    for (Entry& entry : followers_) {
        entry.changed.clear();  // the next picture names the whole screen
        if (isNews(entry.lostTold, loss)) {
            entry.lostTold = loss;
            entry.follower->lost(loss);
        }
    }
}

std::shared_ptr<ScreenPicture> ScreenCapture::freePicture() {
    // One spare is enough. More pile up when a follower was behind for a while.
    std::shared_ptr<ScreenPicture> free;
    bool haveSpare = false;
    std::erase_if(pictures_, [&](const std::shared_ptr<ScreenPicture>& picture) {
        if (picture.use_count() != 1) {
            return false;
        }
        if (!free) {
            free = picture;
            return false;
        }
        return std::exchange(haveSpare, true);
    });
    if (!free) {
        free = std::make_shared<ScreenPicture>();
        const auto width = static_cast<UINT>(screen_.area.width());
        const auto height = static_cast<UINT>(screen_.area.height());
        free->texture = screen_.turn == Turn::None ? graphics::makeTexture(device_, width, height, false)
                                                   : graphics::makeTarget(device_, width, height);
        free->screen = screen_.area;
        pictures_.push_back(free);
    }
    return free;
}

}  // namespace snip::capture
