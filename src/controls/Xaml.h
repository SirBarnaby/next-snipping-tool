#pragma once

// Windows' own controls, as C++ sees them. Only for what runs in a process of its own, such as
// the settings window and the GIF editor.

#include <windows.h>

#include <unknwn.h>

#undef GetCurrentTime  // a macro in windows.h, a method in Windows.UI.Xaml

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>

namespace snip::controls {

namespace xaml = winrt::Windows::UI::Xaml;

}  // namespace snip::controls
