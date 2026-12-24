#include "view/Shot.h"

#include "capture/GdiPicture.h"
#include "core/Freeform.h"
#include "win/Dpi.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stop_token>
#include <thread>
#include <utility>

namespace snip::view {

using namespace std::chrono_literals;

namespace {

unsigned dpiOf(const Rect& screen) {
    const RECT area{screen.left, screen.top, screen.right, screen.bottom};
    return snip::dpiOf(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST));
}

// For a turned screen. GDI is slow, but it only runs from Win+Shift to S. The capture turns such a
// picture too, but nobody has seen that on a real turned screen yet, so snips don't rely on it.
class SlowPictures {
public:
    SlowPictures(graphics::Device device, const Rect& area, capture::Follower& follower)
        : thread_([device = std::move(device), area, &follower](const std::stop_token& stop) {
              while (!stop.stop_requested()) {
                  try {
                      const Time asked = now();
                      const capture::Pointer pointer = capture::pointerWithGdi(area);  // before what takes long
                      const Image image = capture::readWithGdi(area);
                      auto picture = std::make_shared<capture::ScreenPicture>();
                      picture->texture = graphics::makeTexture(device, image.width(), image.height(), false);
                      device.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, image.pixels().data(),
                                                        static_cast<UINT>(image.stride()), 0);
                      picture->screen = area;
                      picture->appeared = asked;
                      follower.take({.picture = std::move(picture), .pictureChanged = true, .changed = {}, .pointer = pointer});
                  } catch (const std::exception&) {
                      follower.lost(capture::Loss::Screen);
                  }
                  std::this_thread::sleep_for(50ms);
              }
          }) {}

private:
    std::jthread thread_;
};

// Each device needs one reader for each thread, and there is one thread for all reading.
capture::PictureReader& readerFor(const graphics::Device& device) {
    thread_local std::vector<std::pair<graphics::Device, std::unique_ptr<capture::PictureReader>>> readers;
    const auto found = std::ranges::find_if(readers, [&](const auto& each) { return each.first.device == device.device; });
    if (found != readers.end()) {
        return *found->second;
    }
    std::erase_if(readers, [](const auto& each) { return FAILED(each.first.device->GetDeviceRemovedReason()); });
    readers.emplace_back(device, std::make_unique<capture::PictureReader>(device));
    return *readers.back().second;
}

}  // namespace

std::vector<Sight> sightsOf(const std::vector<capture::Screens::One>& screens) {
    std::vector<Sight> sights;
    for (const capture::Screens::One& each : screens) {
        Sight sight{.area = each.screen.area, .dpi = dpiOf(each.screen.area), .device = each.device, .follow = {}};
        if (each.screen.turn == Turn::None) {
            sight.follow = [capture = each.capture](capture::Follower& follower) -> std::shared_ptr<void> {
                // The capture has to be there for as long as it is followed.
                struct Following {
                    std::shared_ptr<capture::ScreenCapture> capture;
                    capture::ScreenCapture::Following following;
                };
                return std::make_shared<Following>(Following{capture, capture->follow(follower)});
            };
        } else {
            sight.follow = [device = each.device, area = each.screen.area](capture::Follower& follower) -> std::shared_ptr<void> {
                return std::make_shared<SlowPictures>(device, area, follower);
            };
        }
        sights.push_back(std::move(sight));
    }
    return sights;
}

std::shared_ptr<Shot> Shot::begin(const std::vector<Sight>& sights, Worker& reader, std::function<void()> news, DrawPointer drawPointer) {
    auto shot = std::make_shared<Shot>(Token{}, sights, reader, std::move(news), std::move(drawPointer));
    // Only now, because the pictures can come at once, and then somebody has to own it.
    for (std::size_t i = 0; i < sights.size(); ++i) {
        // The shot is there for as long as this can be called, because it stops following first. To
        // own it here could make it go in the middle of the call, which would wait for itself.
        shot->parts_[i].picture = std::make_unique<SnipPicture>([self = shot.get(), weak = std::weak_ptr(shot), i] {
            self->reader_.add([weak, i] {
                if (const auto still = weak.lock()) {
                    still->read(i);
                }
            });
            self->news_();
        });
        shot->parts_[i].following = sights[i].follow(*shot->parts_[i].picture);
    }
    return shot;
}

Shot::Shot(Token, const std::vector<Sight>& sights, Worker& reader, std::function<void()> news, DrawPointer drawPointer)
    : reader_(reader), news_(std::move(news)), drawPointer_(std::move(drawPointer)) {
    for (const Sight& sight : sights) {
        parts_.push_back({.area = sight.area, .device = sight.device, .picture = {}, .pixels = {}, .readApart = sight.readApart, .shown = {}, .following = {}});
    }
}

void Shot::fix() {
    for (const Part& part : parts_) {
        part.picture->fix(drawPointer_ ? [area = part.area] { return capture::pointerWithGdi(area); } : std::function<capture::Pointer()>{});
    }
}

Image Shot::pixelsOf(const Part& part, const capture::ScreenPicture& picture) {
    capture::PictureReader& reader = readerFor(part.device);
    if (picture.hasPointer) {
        try {
            return part.readApart ? part.readApart(part.area) : reader.read(picture, picture.whole());
        } catch (const std::exception&) {
            // The PC was locked just now, or Windows asks for an administrator. A snip with the pointer in it
            // is better than none.
            capture::ScreenPicture asItCame = picture;
            asItCame.hasPointer = false;
            return reader.read(asItCame, picture.whole());
        }
    }
    return reader.read(picture, picture.whole());
}

void Shot::read(std::size_t screen) {
    const Part& part = parts_[screen];
    const auto picture = part.picture->picture();
    auto pixels = std::make_shared<const Image>(pixelsOf(part, *picture));
    auto shown = isShownAsItCame(*picture) ? nullptr : toShow(part, *pixels);
    {
        const std::scoped_lock lock(mutex_);
        parts_[screen].pixels = std::move(pixels);
        parts_[screen].shown = std::move(shown);
    }
    news_();
}

std::shared_ptr<const capture::ScreenPicture> Shot::toShow(const Part& part, const Image& pixels) const {
    std::shared_ptr<const capture::ScreenPicture> picture = part.picture->picture();
    if (picture->hasPointer) {
        auto without = std::make_shared<capture::ScreenPicture>(*picture);
        without->texture = graphics::makeTexture(part.device, pixels.width(), pixels.height(), false);
        part.device.context->UpdateSubresource(without->texture.Get(), 0, nullptr, pixels.pixels().data(), static_cast<UINT>(pixels.stride()), 0);
        without->hasPointer = false;
        picture = std::move(without);
    }
    capture::Pointer pointer = part.picture->pointer();
    if (!drawPointer_ || !pointer.visible || !pointer.shape) {
        return picture;
    }
    const Rect place = Rect{pointer.corner.x, pointer.corner.y, pointer.corner.x + static_cast<int>(pointer.shape->width),
                            pointer.corner.y + static_cast<int>(pointer.shape->height)}
                           .intersected(picture->whole());
    if (place.empty()) {
        return picture;
    }
    // Only that small place is brought back to the graphics chip. The rest is there already.
    const std::size_t start = static_cast<std::size_t>(place.top) * pixels.stride() + static_cast<std::size_t>(place.left) * Image::BytesPerPixel;
    Image under = Image::fromRows(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()),
                                  pixels.pixels().subspan(start), pixels.stride());
    pointer.corner = {pointer.corner.x - place.left, pointer.corner.y - place.top};
    drawPointer_(under, pointer);
    auto drawn = std::make_shared<capture::ScreenPicture>(*picture);
    drawn->texture = graphics::makeTexture(part.device, pixels.width(), pixels.height(), false);
    part.device.context->CopyResource(drawn->texture.Get(), picture->texture.Get());
    const D3D11_BOX box{static_cast<UINT>(place.left),  static_cast<UINT>(place.top),    0,
                        static_cast<UINT>(place.right), static_cast<UINT>(place.bottom), 1};
    part.device.context->UpdateSubresource(drawn->texture.Get(), 0, &box, under.pixels().data(), static_cast<UINT>(under.stride()), 0);
    return drawn;
}

std::shared_ptr<const capture::ScreenPicture> Shot::picture(std::size_t screen) const {
    auto asItCame = parts_[screen].picture->picture();
    if (!asItCame || isShownAsItCame(*asItCame)) {
        return asItCame;
    }
    const std::scoped_lock lock(mutex_);
    return parts_[screen].shown;
}

std::shared_ptr<const Image> Shot::pixels(std::size_t screen) const {
    const std::scoped_lock lock(mutex_);
    return parts_[screen].pixels;
}

void Shot::letGo() {
    for (Part& part : parts_) {
        if (part.following && part.picture->picture()) {
            part.following.reset();
        }
    }
}

bool Shot::has(const Rect& area) const {
    const std::scoped_lock lock(mutex_);
    return std::ranges::all_of(parts_, [&](const Part& part) { return part.pixels || part.area.intersected(area).empty(); });
}

Image Shot::cut(const Rect& area, std::span<const Point> line) const {
    Image whole(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
    // Between screens of different size there are places that no screen shows. They are black.
    for (std::size_t i = Image::BytesPerPixel - 1; i < whole.pixels().size(); i += Image::BytesPerPixel) {
        whole.pixels()[i] = std::byte{0xFF};
    }
    {
        const std::scoped_lock lock(mutex_);
        for (const Part& part : parts_) {
            const Rect here = area.intersected(part.area);
            if (here.empty() || !part.pixels) {
                continue;
            }
            // The screen may have got another size right then.
            const Rect there = here.moved(-part.area.left, -part.area.top)
                                   .intersected({0, 0, static_cast<int>(part.pixels->width()), static_cast<int>(part.pixels->height())});
            for (int y = there.top; y < there.bottom; ++y) {
                const auto from = std::as_const(*part.pixels).row(static_cast<std::uint32_t>(y));
                const auto to = whole.row(static_cast<std::uint32_t>(y + part.area.top - area.top));
                std::memcpy(to.data() + static_cast<std::size_t>(there.left + part.area.left - area.left) * Image::BytesPerPixel,
                            from.data() + static_cast<std::size_t>(there.left) * Image::BytesPerPixel,
                            static_cast<std::size_t>(there.width()) * Image::BytesPerPixel);
            }
        }
        for (const Part& part : parts_) {
            capture::Pointer pointer = drawPointer_ ? part.picture->pointer() : capture::Pointer{};
            if (pointer.visible && pointer.shape) {
                pointer.corner = {pointer.corner.x + part.area.left - area.left, pointer.corner.y + part.area.top - area.top};
                drawPointer_(whole, pointer);
            }
        }
    }
    return line.empty() ? std::move(whole) : cutOut(whole, area, line);
}

}  // namespace snip::view
