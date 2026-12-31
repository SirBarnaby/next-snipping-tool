#pragma once

#include "controls/Xaml.h"

#include <winrt/Windows.UI.Xaml.Media.Animation.h>

namespace snip::draw {

// Says in Easy mode that the snip is on the clipboard, as Windows' own app does. See theme/Motion.h.
class CopiedSign {
public:
    // The icon of the button, and what lies around the snip meanwhile.
    CopiedSign(const controls::xaml::Controls::FontIcon& icon, const controls::xaml::UIElement& line);

    void show(bool moves);

private:
    controls::xaml::Controls::FontIcon icon_;
    controls::xaml::Media::ScaleTransform size_;  // of the icon
    controls::xaml::UIElement line_;
    controls::xaml::Media::Animation::Storyboard now_{nullptr};
};

}  // namespace snip::draw
