#include "capture/ScreenPicture.h"

#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace snip::capture {

namespace {

// Waiting inside Map would keep everyone else from the graphics chip, such as a snip while a
// recording reads. So this asks again and again, and lets others in between.
D3D11_MAPPED_SUBRESOURCE mapWhenReady(ID3D11DeviceContext& context, ID3D11Texture2D* texture) {
    context.Flush();
    D3D11_MAPPED_SUBRESOURCE map{};
    for (int tries = 0;; ++tries) {
        const HRESULT got = context.Map(texture, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
        if (got != DXGI_ERROR_WAS_STILL_DRAWING) {
            require(got, "reading the picture");
            return map;
        }
        Sleep(tries < 50 ? 0 : 1);
    }
}

}  // namespace

Image PictureReader::read(const ScreenPicture& picture, const Rect& area, Image reuse) {
    const Rect whole{0, 0, picture.screen.width(), picture.screen.height()};
    if (area.empty() || area.intersected(whole) != area) {
        throw std::invalid_argument("the area is not on the screen");
    }
    const auto width = static_cast<UINT>(area.width());
    const auto height = static_cast<UINT>(area.height());

    D3D11_TEXTURE2D_DESC desc{};
    if (readable_) {
        readable_->GetDesc(&desc);
    }
    if (desc.Width != width || desc.Height != height) {
        desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc = {1, 0};
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        require(device_.device->CreateTexture2D(&desc, nullptr, readable_.ReleaseAndGetAddressOf()),
                "a texture to read from");
    }
    const D3D11_BOX box{static_cast<UINT>(area.left),  static_cast<UINT>(area.top),    0,
                        static_cast<UINT>(area.right), static_cast<UINT>(area.bottom), 1};
    device_.context->CopySubresourceRegion(readable_.Get(), 0, 0, 0, 0, picture.texture.Get(), 0, &box);

    Image image = reuse.width() == width && reuse.height() == height ? std::move(reuse) : Image(width, height);
    const D3D11_MAPPED_SUBRESOURCE map = mapWhenReady(*device_.context.Get(), readable_.Get());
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
