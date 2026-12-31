#pragma once

#include "recorder/editor/window/Xaml.h"

// Windows makes its controls large enough for fingers. In a window with this many of them they are as small as
// in other programs for pictures. What a style can't reach is changed here, once a control has been laid out.
namespace snip::recorder::editor {

void makeDense(const xaml::Controls::Slider& slider);
void makeDense(const xaml::Controls::ComboBox& list);
void makeDense(const xaml::Controls::CheckBox& box);
void makeDense(const xaml::Controls::MenuFlyoutItemBase& item);

// The square of a check box stays at its top, so its words have to start higher the larger Windows shows them.
void fitWords(const xaml::Controls::CheckBox& box, int textPercent);

}  // namespace snip::recorder::editor
