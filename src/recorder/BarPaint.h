#pragma once

#include "recorder/BarLayout.h"
#include "ui/Canvas.h"
#include "ui/Paint.h"

namespace snip::recorder {

// `pointed` counts the buttons from left to right.
void paint(const ui::Canvas& canvas, const BarLayout& layout, const ui::Colors& colors,
           const ui::Pointed& pointed = {});

}  // namespace snip::recorder
