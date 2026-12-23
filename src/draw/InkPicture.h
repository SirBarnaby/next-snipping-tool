#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <windows.h>

#include <unknwn.h>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Input.Inking.h>

namespace snip::draw {

using Strokes = winrt::Windows::Foundation::Collections::IIterable<winrt::Windows::UI::Input::Inking::InkStroke>;

// Colors multiplied by their alpha, as Windows' own drawing wants them and files don't have them.
[[nodiscard]] Image multipliedByAlpha(Image picture);

// The part of the picture inside `crop` with these strokes on it, drawn by Windows itself, so
// that they look just as they did on the screen. One unit of a stroke is one pixel.
[[nodiscard]] Image withInk(const Image& picture, const Strokes& strokes, const Rect& crop);

}  // namespace snip::draw
