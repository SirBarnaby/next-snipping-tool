#pragma once

// What the parts of the editor's window share.

#include "controls/Parts.h"

#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <functional>

namespace snip::recorder::editor {

namespace xaml = controls::xaml;
using controls::findInside;
using controls::part;
using controls::visibleIf;
using xaml::Automation::AutomationProperties;

// How a part of the window changes the model: does it, and then everything shows what is so now. If
// it fails, as with a full disk, the window says so.
using Change = std::function<void(const std::function<void()>& how)>;
// Does something on the window's thread, a little later. Comes from any thread.
using Later = std::function<void(std::function<void()>)>;

}  // namespace snip::recorder::editor
