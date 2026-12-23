#pragma once

#include "core/Image.h"
#include "ui/Canvas.h"
#include "ui/PanelLayout.h"

#include <functional>

namespace snip::ui {

// A made-up page with a title, some lines and a chart, to show how things look without anyone's
// real screen.
[[nodiscard]] Image samplePage(std::uint32_t width, std::uint32_t height);
[[nodiscard]] PanelFacts samplePanel();

// Draws into memory instead of onto the screen. COM must be initialized.
[[nodiscard]] Image drawImage(Size size, Fonts& fonts,
                              const std::function<void(const Canvas& canvas, ID2D1RenderTarget& target)>& draw);

// A picture as Direct2D draws it.
[[nodiscard]] ComPtr<ID2D1Bitmap> toBitmap(ID2D1RenderTarget& target, const Image& image);

}  // namespace snip::ui
