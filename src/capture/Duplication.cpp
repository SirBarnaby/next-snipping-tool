#include "capture/Duplication.h"

#include <span>

namespace snip::capture {

namespace {

Rect toRect(const RECT& rect) {
    return {rect.left, rect.top, rect.right, rect.bottom};
}

PointerShape toShape(const DXGI_OUTDUPL_POINTER_SHAPE_INFO& info, std::vector<std::byte> bytes) {
    PointerShape shape;
    shape.width = info.Width;
    shape.height = info.Height;
    shape.stride = info.Pitch;
    shape.hotspot = {info.HotSpot.x, info.HotSpot.y};
    shape.bytes = std::move(bytes);
    if (info.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME) {
        shape.kind = PointerShape::Kind::Monochrome;
        shape.height /= 2;  // Windows counts the rows of both masks
    } else if (info.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR) {
        shape.kind = PointerShape::Kind::MaskedColor;
    }
    return shape;
}

}  // namespace

Duplication::Duplication(const graphics::Device& device, const Screen& screen) {
    require(screen.output->DuplicateOutput(device.device.Get(), &duplication_), "DuplicateOutput");
    DXGI_OUTDUPL_DESC desc{};
    duplication_->GetDesc(&desc);
    if (static_cast<std::int32_t>(desc.ModeDesc.Width) != screen.area.width() ||
        static_cast<std::int32_t>(desc.ModeDesc.Height) != screen.area.height()) {
        // It was given another size since findScreens().
        require(DXGI_ERROR_ACCESS_LOST, "the size of the screen");
    }
}

std::optional<Duplication::Loan> Duplication::next() {
    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> resource;
    const HRESULT got = duplication_->AcquireNextFrame(0, &info, &resource);
    if (got == DXGI_ERROR_WAIT_TIMEOUT) {
        return std::nullopt;
    }
    require(got, "AcquireNextFrame");
    // Made before anything can fail, so that the picture is always given back.
    Loan loan(duplication_.Get());
    loan.pointerChanged_ = readPointer(info);
    if (info.LastPresentTime.QuadPart != 0) {
        require(resource.As(&loan.picture_), "the picture of the screen");
        loan.appeared_ = fromTicks(info.LastPresentTime.QuadPart);
        loan.changed_ = readChanges(info);
    }
    return loan;
}
std::vector<Rect> Duplication::readChanges(const DXGI_OUTDUPL_FRAME_INFO& info) {
    std::vector<Rect> changed;
    if (info.TotalMetadataBufferSize == 0) {
        return changed;
    }
    if (details_.size() < info.TotalMetadataBufferSize) {
        details_.resize(info.TotalMetadataBufferSize);
    }
    UINT size = 0;
    auto* const moves = reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(details_.data());
    require(duplication_->GetFrameMoveRects(static_cast<UINT>(details_.size()), moves, &size), "GetFrameMoveRects");
    for (const DXGI_OUTDUPL_MOVE_RECT& move : std::span(moves, size / sizeof *moves)) {
        changed.push_back(toRect(move.DestinationRect));
    }
    auto* const dirty = reinterpret_cast<RECT*>(details_.data());
    require(duplication_->GetFrameDirtyRects(static_cast<UINT>(details_.size()), dirty, &size), "GetFrameDirtyRects");
    for (const RECT& rect : std::span(dirty, size / sizeof *dirty)) {
        changed.push_back(toRect(rect));
    }
    return changed;
}

bool Duplication::readPointer(const DXGI_OUTDUPL_FRAME_INFO& info) {
    if (info.LastMouseUpdateTime.QuadPart == 0) {
        return false;
    }
    pointer_.visible = info.PointerPosition.Visible != FALSE;
    if (pointer_.visible) {
        pointer_.corner = {info.PointerPosition.Position.x, info.PointerPosition.Position.y};
    }
    if (info.PointerShapeBufferSize != 0) {
        std::vector<std::byte> bytes(info.PointerShapeBufferSize);
        DXGI_OUTDUPL_POINTER_SHAPE_INFO shape{};
        UINT size = 0;
        require(duplication_->GetFramePointerShape(info.PointerShapeBufferSize, bytes.data(), &size, &shape),
                "GetFramePointerShape");
        pointer_.shape = std::make_shared<const PointerShape>(toShape(shape, std::move(bytes)));
    }
    return true;
}

}  // namespace snip::capture
