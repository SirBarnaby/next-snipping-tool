#include "editing/Sizes.h"

namespace snip::editing {

bool isOfCrop(Setting setting) noexcept {
    return setting == Setting::CropLeft || setting == Setting::CropTop || setting == Setting::CropWidth || setting == Setting::CropHeight;
}

std::int32_t cropValue(const Area& frame, Setting setting) noexcept {
    switch (setting) {
        case Setting::CropLeft: return static_cast<std::int32_t>(frame.left);
        case Setting::CropTop: return static_cast<std::int32_t>(frame.top);
        case Setting::CropWidth: return static_cast<std::int32_t>(frame.width());
        default: return static_cast<std::int32_t>(frame.height());
    }
}

Limits cropLimits(const Area& frame, Extent picture, Setting setting) noexcept {
    switch (setting) {
        case Setting::CropLeft: return {0, static_cast<std::int32_t>(picture.width - frame.width())};
        case Setting::CropTop: return {0, static_cast<std::int32_t>(picture.height - frame.height())};
        case Setting::CropWidth: return {1, static_cast<std::int32_t>(picture.width - frame.left)};
        default: return {1, static_cast<std::int32_t>(picture.height - frame.top)};
    }
}

Area cropWith(const Area& frame, Setting setting, std::int32_t value) noexcept {
    const auto next = static_cast<std::uint32_t>(value);
    Area moved = frame;
    switch (setting) {
        case Setting::CropLeft:
            moved.left = next;
            moved.right = next + frame.width();
            break;
        case Setting::CropTop:
            moved.top = next;
            moved.bottom = next + frame.height();
            break;
        case Setting::CropWidth: moved.right = frame.left + next; break;
        default: moved.bottom = frame.top + next; break;
    }
    return moved;
}

void setSize(Framing& framing, Setting setting, std::int32_t value, bool keepsShape) noexcept {
    const auto size = static_cast<std::uint32_t>(value);
    const bool isWidth = setting == Setting::Width;
    if (setting == Setting::Scale) {
        framing.scaleTo(size);
    } else if (keepsShape) {
        framing.fitTo(isWidth ? Extent{.width = size, .height = 0} : Extent{.width = 0, .height = size});
    } else {
        framing.resize({.width = isWidth ? size : framing.width(), .height = isWidth ? framing.height() : size});
    }
}

}  // namespace snip::editing
