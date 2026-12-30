#include "graphics/Composition.h"

#include <dxgi1_2.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

namespace snip::graphics {

namespace {

// Windows wants colors already multiplied by how solid they are.
std::uint32_t multiplied(look::Color color) noexcept {
    const auto part = [&](std::uint8_t value) { return static_cast<std::uint32_t>((value * color.alpha + 127) / 255); };
    return static_cast<std::uint32_t>(color.alpha) << 24 | part(color.red) << 16 | part(color.green) << 8 | part(color.blue);
}

// Where a new part of a surface has to be drawn. Windows keeps several in one texture.
class Drawing {
public:
    Drawing(IDCompositionSurface& surface, const Rect& part) : surface_(surface) {
        const RECT area{part.left, part.top, part.right, part.bottom};
        POINT at{};
        require(surface.BeginDraw(&area, IID_PPV_ARGS(&texture_), &at), "BeginDraw");
        box_ = {static_cast<UINT>(at.x), static_cast<UINT>(at.y), 0, static_cast<UINT>(at.x + part.width()),
                static_cast<UINT>(at.y + part.height()), 1};
    }
    ~Drawing() { surface_.EndDraw(); }
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;

    [[nodiscard]] ID3D11Texture2D* texture() const noexcept { return texture_.Get(); }
    [[nodiscard]] const D3D11_BOX& box() const noexcept { return box_; }

private:
    IDCompositionSurface& surface_;
    ComPtr<ID3D11Texture2D> texture_;
    D3D11_BOX box_{};
};

}  // namespace

Composition::Composition(Device device, HWND window) : device_(std::move(device)) {
    ComPtr<IDXGIDevice> dxgi;
    require(device_.device.As(&dxgi), "IDXGIDevice");
    require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition_)), "DCompositionCreateDevice");
    require(composition_->CreateTargetForHwnd(window, TRUE, &target_), "CreateTargetForHwnd");
    require(composition_->CreateVisual(&root_), "CreateVisual");
    // One pixel of a color is made as large as needed, with sharp edges.
    require(root_->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR), "SetBitmapInterpolationMode");
    require(root_->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD), "SetBorderMode");
    require(target_->SetRoot(root_.Get()), "SetRoot");
}

void Composition::setSmooth(Layer& layer, bool isSmooth) {
    require(layer.visual->SetBitmapInterpolationMode(isSmooth ? DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR
                                                              : DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR),
            "SetBitmapInterpolationMode");
    isNew_ = true;
}

Composition::Surface Composition::makeSurface(int width, int height, bool isOpaque) const {
    Surface surface;
    require(composition_->CreateSurface(static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_B8G8R8A8_UNORM,
                                        isOpaque ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED, &surface),
            "CreateSurface");
    return surface;
}

Composition::Surface Composition::makeColor(look::Color color) const {
    auto surface = makeSurface(1, 1, false);
    const std::uint32_t pixel = multiplied(color);
    const Drawing drawing(*surface.Get(), {0, 0, 1, 1});
    device_.context->UpdateSubresource(drawing.texture(), 0, &drawing.box(), &pixel, sizeof pixel, 0);
    return surface;
}

void Composition::add(Layer& layer) {
    require(composition_->CreateVisual(&layer.visual), "CreateVisual");
    // Behind no other one, which means on top of all of them.
    require(root_->AddVisual(layer.visual.Get(), FALSE, nullptr), "AddVisual");
}

void Composition::setContent(Layer& layer, IDCompositionSurface* surface) {
    if (layer.shown != surface) {
        require(layer.visual->SetContent(surface), "SetContent");
        layer.shown = surface;
        isNew_ = true;
    }
}

void Composition::remove(Layer& layer) {
    setContent(layer, nullptr);
}

void Composition::fill(Layer& layer, IDCompositionSurface* color, const Rect& place) {
    setContent(layer, place.empty() ? nullptr : color);
    if (place.empty() || place == layer.place) {
        return;
    }
    // As many times as large as the one pixel of the color.
    const D2D_MATRIX_3X2_F shape{static_cast<float>(place.width()), 0, 0, static_cast<float>(place.height()),
                                 static_cast<float>(place.left), static_cast<float>(place.top)};
    require(layer.visual->SetTransform(shape), "SetTransform");
    layer.place = place;
    isNew_ = true;
}

void Composition::makeRoom(Layer& layer, int width, int height, bool isOpaque) {
    layer.surface = makeSurface(width, height, isOpaque);
    layer.width = width;
    layer.height = height;
    layer.place = {};
    setContent(layer, nullptr);
}

void Composition::draw(Layer& layer, const Image& part, const Rect& place) {
    const Drawing drawing(*layer.surface.Get(), place);
    device_.context->UpdateSubresource(drawing.texture(), 0, &drawing.box(), part.pixels().data(), static_cast<UINT>(part.stride()), 0);
    isNew_ = true;
}

void Composition::draw(Layer& layer, ID3D11Texture2D* picture, const Rect& place) {
    const Drawing drawing(*layer.surface.Get(), place);
    const D3D11_BOX from{0, 0, 0, static_cast<UINT>(place.width()), static_cast<UINT>(place.height()), 1};
    device_.context->CopySubresourceRegion(drawing.texture(), 0, drawing.box().left, drawing.box().top, 0, picture, 0, &from);
    isNew_ = true;
}

void Composition::put(Layer& layer, Point corner, std::optional<Rect> shownAs) {
    const int width = shownAs ? shownAs->width() : layer.width;
    const int height = shownAs ? shownAs->height() : layer.height;
    const Rect place{corner.x, corner.y, corner.x + width, corner.y + height};
    setContent(layer, layer.surface.Get());
    if (place == layer.place) {
        return;
    }
    const D2D_MATRIX_3X2_F shape{static_cast<float>(width) / static_cast<float>(layer.width), 0, 0,
                                 static_cast<float>(height) / static_cast<float>(layer.height), static_cast<float>(corner.x),
                                 static_cast<float>(corner.y)};
    require(layer.visual->SetTransform(shape), "SetTransform");
    layer.place = place;
    isNew_ = true;
}

void Composition::crop(Layer& layer, const std::optional<Rect>& part) {
    if (part == layer.part) {
        return;
    }
    if (part) {
        require(layer.visual->SetClip(D2D_RECT_F{static_cast<float>(part->left), static_cast<float>(part->top), static_cast<float>(part->right),
                                                 static_cast<float>(part->bottom)}),
                "SetClip");
    } else {
        require(layer.visual->SetClip(nullptr), "SetClip");
    }
    layer.part = part;
    isNew_ = true;
}

void Composition::needEffect() {
    if (!effect_) {
        require(composition_->CreateEffectGroup(&effect_), "CreateEffectGroup");
        require(root_->SetEffect(effect_.Get()), "SetEffect");
    }
}

void Composition::setOpacity(double opacity) {
    needEffect();
    require(effect_->SetOpacity(static_cast<float>(std::clamp(opacity, 0.0, 1.0))), "SetOpacity");
    isNew_ = true;
}

ComPtr<IDCompositionAnimation> Composition::animation(const motion::Path& path) const {
    ComPtr<IDCompositionAnimation> made;
    require(composition_->CreateAnimation(&made), "CreateAnimation");
    for (const motion::Piece& piece : motion::piecesOf(path)) {
        const auto& [still, speed, second, third] = piece.factors;
        require(made->AddCubic(piece.begins, static_cast<float>(still), static_cast<float>(speed), static_cast<float>(second), static_cast<float>(third)),
                "AddCubic");
    }
    require(made->End(std::chrono::duration<double>(path.lasts()).count(), static_cast<float>(path.to())), "End");
    return made;
}

void Composition::move(const CardMotion& motion, const Rect& card, double distance) {
    needEffect();
    if (!turning_) {
        Turning made;
        require(composition_->CreateScaleTransform3D(&made.scale), "CreateScaleTransform3D");
        require(composition_->CreateRotateTransform3D(&made.tilt), "CreateRotateTransform3D");
        require(composition_->CreateRotateTransform3D(&made.turn), "CreateRotateTransform3D");
        require(composition_->CreateMatrixTransform3D(&made.eye), "CreateMatrixTransform3D");
        // A new one turns around the axis that points at whoever looks.
        require(made.tilt->SetAxisX(1), "SetAxisX");
        require(made.tilt->SetAxisZ(0), "SetAxisZ");
        require(made.turn->SetAxisY(1), "SetAxisY");
        require(made.turn->SetAxisZ(0), "SetAxisZ");
        // In the order in which Windows' own notifications do it
        std::array<IDCompositionTransform3D*, 4> parts{made.scale.Get(), made.tilt.Get(), made.turn.Get(), made.eye.Get()};
        require(composition_->CreateTransform3DGroup(parts.data(), static_cast<UINT>(parts.size()), &made.all), "CreateTransform3DGroup");
        require(effect_->SetTransform3D(made.all.Get()), "SetTransform3D");
        require(root_->SetBorderMode(DCOMPOSITION_BORDER_MODE_SOFT), "SetBorderMode");  // no edge is straight any more
        turning_ = std::move(made);
    }
    const Turning& parts = *turning_;
    const float x = static_cast<float>(card.left + card.right) / 2;
    const float y = static_cast<float>(card.top + card.bottom) / 2;
    const auto turnAroundMiddle = [&](auto& part) {
        require(part.SetCenterX(x), "SetCenterX");
        require(part.SetCenterY(y), "SetCenterY");
    };
    turnAroundMiddle(*parts.scale.Get());
    turnAroundMiddle(*parts.tilt.Get());
    turnAroundMiddle(*parts.turn.Get());
    // What is further away looks smaller, and the middle stays where it is.
    const auto away = static_cast<float>(1 / distance);
    require(parts.eye->SetMatrix(D3DMATRIX{1, 0, 0, 0, 0, 1, 0, 0, x * away, y * away, 1, away, 0, 0, 0, 1}), "SetMatrix");

    require(parts.tilt->SetAngle(animation(motion.tilt).Get()), "SetAngle");
    require(parts.turn->SetAngle(animation(motion.turn).Get()), "SetAngle");
    const auto scale = animation(motion.scale);
    require(parts.scale->SetScaleX(scale.Get()), "SetScaleX");
    require(parts.scale->SetScaleY(scale.Get()), "SetScaleY");
    require(effect_->SetOpacity(animation(motion.opacity).Get()), "SetOpacity");
    isNew_ = true;
}

bool Composition::isLost() const {
    BOOL isValid = FALSE;
    return FAILED(composition_->CheckDeviceState(&isValid)) || !isValid;
}

void Composition::show() {
    if (std::exchange(isNew_, false)) {
        require(composition_->Commit(), "Commit");
    }
}

}  // namespace snip::graphics
