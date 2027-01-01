#pragma once

#include "editing/Framing.h"
#include "editing/Settings.h"

#include <cstdint>

// The settings for how much of a picture stays, and how large that becomes.
namespace snip::editing {

// CropLeft, CropTop, CropWidth and CropHeight, of the frame that is dragged for cropping.
[[nodiscard]] bool isOfCrop(Setting setting) noexcept;
[[nodiscard]] std::int32_t cropValue(const Area& frame, Setting setting) noexcept;
[[nodiscard]] Limits cropLimits(const Area& frame, Extent picture, Setting setting) noexcept;
[[nodiscard]] Area cropWith(const Area& frame, Setting setting, std::int32_t value) noexcept;

// Width, Height and Scale. With `keepsShape` width and height change together.
void setSize(Framing& framing, Setting setting, std::int32_t value, bool keepsShape) noexcept;

}  // namespace snip::editing
