#pragma once

#include "marks/Mark.h"

#include <string>

namespace snip::marks {

// What Narrator calls it: what it is, with its words or its number, and where.
[[nodiscard]] std::wstring nameOf(const Mark& mark, bool withWords = true);

}  // namespace snip::marks
