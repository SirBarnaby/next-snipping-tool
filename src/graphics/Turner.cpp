#include "graphics/Turner.h"

#include <dxgi1_2.h>

namespace snip::graphics {

namespace {

D2D1_MATRIX_3X2_F matrixOf(Turn turn, D2D1_SIZE_U size) {
    const auto width = static_cast<float>(size.width);
    const auto height = static_cast<float>(size.height);
    switch (turn) {
        case Turn::Quarter: return D2D1::Matrix3x2F(0, 1, -1, 0, height, 0);
        case Turn::Half: return D2D1::Matrix3x2F(-1, 0, 0, -1, width, height);
        case Turn::ThreeQuarters: return D2D1::Matrix3x2F(0, -1, 1, 0, 0, width);
        default: return D2D1::Matrix3x2F::Identity();
    }
}

}  // namespace

Turner::Turner(const Device& device) {
    ComPtr<IDXGIDevice> dxgi;
    require(device.device.As(&dxgi), "IDXGIDevice");
    require(device.context.As(&chip_), "ID3D11Multithread");
    ComPtr<ID2D1Factory1> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<ID2D1Device> drawing;
    require(factory->CreateDevice(dxgi.Get(), &drawing), "ID2D1Device");
    require(drawing->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &drawing_), "ID2D1DeviceContext");
}

ComPtr<ID2D1Bitmap1> Turner::bitmapOf(ID3D11Texture2D* texture, D2D1_BITMAP_OPTIONS options) const {
    ComPtr<IDXGISurface> surface;
    require(texture->QueryInterface(IID_PPV_ARGS(&surface)), "IDXGISurface");
    ComPtr<ID2D1Bitmap1> bitmap;
    const auto how = D2D1::BitmapProperties1(options, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    require(drawing_->CreateBitmapFromDxgiSurface(surface.Get(), &how, &bitmap), "a bitmap of the screen");
    return bitmap;
}

void Turner::turn(ID3D11Texture2D* from, Turn turn, ID3D11Texture2D* into) const {
    // Others use the chip meanwhile, such as a snip. What they do must not come between these steps.
    struct Alone {
        ID3D11Multithread& chip;
        explicit Alone(ID3D11Multithread& all) : chip(all) { chip.Enter(); }
        ~Alone() { chip.Leave(); }
        Alone(const Alone&) = delete;
        Alone& operator=(const Alone&) = delete;
    } const alone(*chip_.Get());

    const auto picture = bitmapOf(from, D2D1_BITMAP_OPTIONS_NONE);
    const auto target = bitmapOf(into, D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    drawing_->SetTarget(target.Get());
    drawing_->BeginDraw();
    drawing_->SetTransform(matrixOf(turn, picture->GetPixelSize()));
    drawing_->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
    drawing_->DrawBitmap(picture.Get(), nullptr, 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    const HRESULT drawn = drawing_->EndDraw();
    drawing_->SetTarget(nullptr);
    require(drawn, "turning the picture of the screen");
}

}  // namespace snip::graphics
