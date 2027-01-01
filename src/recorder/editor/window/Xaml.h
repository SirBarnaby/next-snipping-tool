#pragma once

// What the parts of the editor's window share.

#include "editing/window/Common.h"
#include "editing/window/Dense.h"
#include "editing/window/Xaml.h"

namespace snip::recorder::editor {

namespace xaml = controls::xaml;
using controls::findInside;
using controls::part;
using controls::visibleIf;
using editing::addChoice;
using editing::Change;
using editing::fitWords;
using editing::Later;
using editing::makeDense;
using editing::newMenu;
using editing::setName;
using xaml::Automation::AutomationProperties;

}  // namespace snip::recorder::editor
