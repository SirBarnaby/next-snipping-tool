#include "capture/ScreenPicture.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace snip::capture {

PictureReader::PictureReader(graphics::Device device)
    : device_(std::move(device)), done_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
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

Image PictureReader::read(const ScreenPicture& picture, const Rect& area, Image reuse) {
    if (area.empty() || area.intersected(picture.whole()) != area) {
        throw std::invalid_argument("the area is not in the picture");
    }
    const auto width = static_cast<UINT>(area.width());
    const auto height = static_cast<UINT>(area.height());
    makeRoom(width, height);
    const D3D11_BOX box{static_cast<UINT>(area.left),  static_cast<UINT>(area.top),    0,
                        static_cast<UINT>(area.right), static_cast<UINT>(area.bottom), 1};
    device_.context->CopySubresourceRegion(readable_.Get(), 0, 0, 0, 0, picture.texture.Get(), 0, &box);
    // Starts the copy and tells when it is done. Waiting inside Map would keep everyone else from
    // the graphics chip, such as a snip while a recording reads.
    require(queue_->EnqueueSetEvent(done_.get()), "EnqueueSetEvent");

    // Meanwhile there is time to get memory.
    Image image = reuse.width() == width && reuse.height() == height ? std::move(reuse) : Image(width, height);
    WaitForSingleObject(done_.get(), INFINITE);
    D3D11_MAPPED_SUBRESOURCE map{};
    require(device_.context->Map(readable_.Get(), 0, D3D11_MAP_READ, 0, &map), "reading the picture");
    const auto* source = static_cast<const std::byte*>(map.pData);
    std::byte* target = image.pixels().data();
    for (UINT y = 0; y < height; ++y, source += map.RowPitch, target += image.stride()) {
        for (UINT x = 0; x < width; ++x) {
            std::uint32_t pixel = 0;
            std::memcpy(&pixel, source + std::size_t{x} * 4, sizeof pixel);
            pixel |= 0xFF000000u;  // Windows leaves anything in the alpha
            std::memcpy(target + std::size_t{x} * 4, &pixel, sizeof pixel);
        }
    }
    device_.context->Unmap(readable_.Get(), 0);
    return image;
}

}  // namespace snip::capture
