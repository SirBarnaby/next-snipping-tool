#include "capture/ScreenPicture.h"

#include "capture/GdiPicture.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace snip::capture {

namespace {

Rect allOf(const ScreenPicture& picture, std::span<const Rect> areas) {
    Rect all;
    for (const Rect& area : areas) {
        if (area.empty() || area.intersected(picture.whole()) != area) {
            throw std::invalid_argument("the area is not in the picture");
        }
        all = all.united(area);
    }
    return all;
}

}  // namespace

PictureReader::PictureReader(graphics::Device device, ReadApart readApart)
    : device_(std::move(device)), readApart_(readApart ? std::move(readApart) : readWithGdi), done_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!done_) {
        throwLastError("CreateEvent");
    }
    require(device_.device.As(&queue_), "IDXGIDevice2");
}

void PictureReader::makeRoom(UINT width, UINT height) {
    if (width <= width_ && height <= height_) {
        return;
    }
    // Snips nearly always differ in size, so this only ever grows.
    width_ = std::max(width, width_);
    height_ = std::max(height, height_);
    readable_.Reset();
    readable_ = graphics::makeTexture(device_, width_, height_, true);
}

void PictureReader::askFor(const ScreenPicture& picture, std::span<const Rect> areas, const Rect& all) {
    makeRoom(static_cast<UINT>(all.width()), static_cast<UINT>(all.height()));
    for (const Rect& area : areas) {
        const D3D11_BOX box{static_cast<UINT>(area.left),  static_cast<UINT>(area.top),    0,
                            static_cast<UINT>(area.right), static_cast<UINT>(area.bottom), 1};
        device_.context->CopySubresourceRegion(readable_.Get(), 0, static_cast<UINT>(area.left - all.left),
                                               static_cast<UINT>(area.top - all.top), 0, picture.texture.Get(), 0, &box);
    }
    // Starts the copy and tells when it is done. Waiting inside Map would keep everyone else from
    // the graphics chip, such as a snip while a recording reads.
    require(queue_->EnqueueSetEvent(done_.get()), "EnqueueSetEvent");
}

void PictureReader::waitAndTake(std::span<const Rect> areas, const Rect& all, const Take& take) {
    WaitForSingleObject(done_.get(), INFINITE);
    D3D11_MAPPED_SUBRESOURCE map{};
    require(device_.context->Map(readable_.Get(), 0, D3D11_MAP_READ, 0, &map), "reading the picture");
    struct Unmapper {
        const graphics::Device& device;
        ID3D11Texture2D* texture;
        ~Unmapper() { device.context->Unmap(texture, 0); }
    } const unmapper{device_, readable_.Get()};
    const auto* const first = static_cast<const std::byte*>(map.pData);
    for (const Rect& area : areas) {
        take(area, first + static_cast<std::size_t>(area.top - all.top) * map.RowPitch +
                       static_cast<std::size_t>(area.left - all.left) * Image::BytesPerPixel,
             map.RowPitch);
    }
}

void PictureReader::read(const ScreenPicture& picture, std::span<const Rect> areas, const Take& take) {
    if (areas.empty()) {
        return;
    }
    const Rect all = allOf(picture, areas);
    if (!picture.hasPointer) {
        askFor(picture, areas, all);
        waitAndTake(areas, all, take);
        return;
    }
    // At once for all of them, so that they are of the same moment.
    const Image image = readApart_(all.moved(picture.screen.left, picture.screen.top));
    for (const Rect& area : areas) {
        take(area, image.row(static_cast<std::uint32_t>(area.top - all.top)).data() + static_cast<std::size_t>(area.left - all.left) * Image::BytesPerPixel,
             image.stride());
    }
}

Image PictureReader::read(const ScreenPicture& picture, const Rect& area) {
    const std::span<const Rect> one(&area, 1);
    const Rect all = allOf(picture, one);
    if (picture.hasPointer) {
        return readApart_(all.moved(picture.screen.left, picture.screen.top));
    }
    askFor(picture, one, all);
    // Meanwhile there is time to get memory.
    Image image(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
    waitAndTake(one, all, [&image](const Rect&, const std::byte* rows, std::size_t stride) {
        for (std::uint32_t y = 0; y < image.height(); ++y, rows += stride) {
            std::byte* const target = image.row(y).data();
            for (std::size_t x = 0; x < image.width(); ++x) {
                std::uint32_t pixel = 0;
                std::memcpy(&pixel, rows + x * Image::BytesPerPixel, sizeof pixel);
                pixel |= 0xFF000000u;  // Windows leaves anything in the alpha
                std::memcpy(target + x * Image::BytesPerPixel, &pixel, sizeof pixel);
            }
        }
    });
    return image;
}

}  // namespace snip::capture
