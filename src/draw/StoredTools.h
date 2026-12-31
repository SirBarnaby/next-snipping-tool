#pragma once

#include "core/Settings.h"
#include "draw/DrawModel.h"

// How the tools were used last, for the next snip.
namespace snip::draw {

// Anything that is missing or makes no sense stays as it is.
void loadTools(DrawModel& model, const ReadValue& read);
void saveTools(const DrawModel& model, const WriteValue& write);

}  // namespace snip::draw
