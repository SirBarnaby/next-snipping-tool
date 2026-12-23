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

// After a refusal the next tries come further and further apart. While the display is off,
// trying in a loop could wake it.
constexpr Time FirstRetry = 200ms;
constexpr Time LastRetry = 3200ms;

// Windows rounds short waits up to 16 ms unless a program asks for better. Only while someone
// follows, since it costs power.
class FineWaits {
public:
    FineWaits() noexcept { timeBeginPeriod(1); }
    ~FineWaits() { timeEndPeriod(1); }
    FineWaits(const FineWaits&) = delete;
    FineWaits& operator=(const FineWaits&) = delete;
};

Loss lossOf(const std::exception& error, const graphics::Device& device) {
    const auto* const system = dynamic_cast<const std::system_error*>(&error);
    const HRESULT code = system ? system->code().value() : E_FAIL;
    const bool reset = code == DXGI_ERROR_DEVICE_REMOVED || code == DXGI_ERROR_DEVICE_RESET ||
                       FAILED(device.device->GetDeviceRemovedReason());
    return reset ? Loss::Graphics : Loss::Screen;
}

}  // namespace

ScreenCapture::ScreenCapture(graphics::Device device, Screen screen)
    : device_(std::move(device)), screen_(std::move(screen)) {
    if (screen_.turned) {
        throw std::invalid_argument("turned screens are not captured yet");
    }
    thread_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

ScreenCapture::Following ScreenCapture::follow(Follower& follower) {
    const std::scoped_lock lock(mutex_);
    Entry entry{.id = ++latestId_, .follower = &follower, .due = now(), .pictureChanged = latest_ != nullptr,
                .pointerChanged = true, .lostTold = false, .changed = {}};
    entry.changed.add(wholeScreen());
    followers_.push_back(std::move(entry));
    followersChanged_ = true;
    changed_.notify_all();
    return {this, latestId_};
}

void ScreenCapture::leave(std::uint64_t id) noexcept {
    const std::scoped_lock lock(mutex_);
    followers_.remove_if([id](const Entry& entry) { return entry.id == id; });
    followersChanged_ = true;
    changed_.notify_all();
}

void ScreenCapture::run(const std::stop_token& stop) {
    Time retry = FirstRetry;
    for (;;) {
        {
            std::unique_lock lock(mutex_);
            latest_.reset();
            pictures_.clear();
            if (!changed_.wait(lock, stop, [this] { return !followers_.empty(); })) {
                return;
            }
        }
        try {
            capture(stop, retry);
        } catch (const std::exception& error) {
            tellLost(lossOf(error, device_));
            std::unique_lock lock(mutex_);
            changed_.wait_for(lock, stop, retry, [this] { return followers_.empty(); });
            retry = followers_.empty() ? FirstRetry : std::min(retry * 2, LastRetry);
        }
    }
}

void ScreenCapture::capture(const std::stop_token& stop, Time& retry) {
    const FineWaits fineWaits;
    Duplication duplication(device_, screen_);
    retry = FirstRetry;
    // The picture usually comes within a redraw or two. If it doesn't, GDI is asked, so that a
    // snip never waits for something to move.
    const Time patience = now() + std::max<Time>(2 * screen_.redraw, 20ms);
    const Rect whole = wholeScreen();
    bool havePicture = false;
    bool changesKnown = false;  // from the second picture of the duplication on

    while (waitForLook(stop)) {
        {
            const auto loan = duplication.next();
            if (loan && loan->pointerChanged()) {
                const std::scoped_lock lock(mutex_);
                pointer_ = duplication.pointer();
                std::ranges::for_each(followers_, [](Entry& entry) { entry.pointerChanged = true; });
            }
            if (loan && loan->picture()) {
                auto picture = freePicture();
                device_.context->CopyResource(picture->texture.Get(), loan->picture());
                picture->appeared = loan->appeared();
                keep(std::move(picture), changesKnown ? std::span<const Rect>(loan->changed()) : std::span(&whole, 1));
                havePicture = changesKnown = true;
            }
        }
        if (!havePicture && now() >= patience) {
            const Time asked = now();
            const Image image = readWithGdi(screen_.area);
            auto picture = freePicture();
            device_.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, image.pixels().data(),
                                               static_cast<UINT>(image.stride()), 0);
            picture->appeared = asked;
            keep(std::move(picture), std::span(&whole, 1));
            havePicture = true;
        }
    }
}

bool ScreenCapture::waitForLook(const std::stop_token& stop) {
    // Often enough to see each picture early in its redraw.
    const Time step = std::clamp<Time>(screen_.redraw / 4, 1ms, 3ms);
    std::unique_lock lock(mutex_);
    for (bool waited = false;; waited = true) {
        followersChanged_ = false;
        bool someoneLooks = false;
        Time nextDue = Time::max();
        for (Entry& entry : followers_) {
            if (latest_ && (entry.pictureChanged || entry.pointerChanged) && entry.due <= now()) {
                handTo(entry);
            }
            if (entry.due <= now()) {
                someoneLooks = true;
            } else {
                nextDue = std::min(nextDue, entry.due);
            }
        }
        if (stop.stop_requested() || followers_.empty()) {
            return false;
        }
        if (someoneLooks && waited) {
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
                          .changed = entry.pictureChanged ? entry.changed.areas() : std::span<const Rect>{},
                          .pointer = pointer_});
    entry.pictureChanged = false;
    entry.pointerChanged = false;
    entry.changed.clear();
    entry.due = entry.follower->nextLook(now());
    entry.lostTold = false;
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
    latest_.reset();
    for (Entry& entry : followers_) {
        entry.pictureChanged = false;
        entry.pointerChanged = true;
        entry.changed.clear();
        if (!std::exchange(entry.lostTold, true)) {
            entry.follower->lost(loss);
        }
    }
}

std::shared_ptr<ScreenPicture> ScreenCapture::freePicture() {
    const auto unused = std::ranges::find_if(pictures_, [](const auto& picture) { return picture.use_count() == 1; });
    if (unused != pictures_.end()) {
        return *unused;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(screen_.area.width());
    desc.Height = static_cast<UINT>(screen_.area.height());
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc = {1, 0};
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    auto picture = std::make_shared<ScreenPicture>();
    require(device_.device->CreateTexture2D(&desc, nullptr, &picture->texture), "a texture for the screen");
    picture->screen = screen_.area;
    pictures_.push_back(picture);
    return picture;
}

}  // namespace snip::capture
