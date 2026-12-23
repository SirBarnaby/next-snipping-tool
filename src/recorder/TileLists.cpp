#include "recorder/TileLists.h"

#include "recorder/HashOfBytes.h"

#include <span>

namespace snip::recorder {

const TileLists::Part* TileLists::keep(const Part& part) {
    if (const auto known = known_.find(&part); known != known_.end()) {
        return *known;
    }
    const Part* const kept = &parts_.emplace_back(part);
    known_.insert(kept);
    return kept;
}

std::size_t TileLists::HashOfPart::operator()(const Part* part) const noexcept {
    return static_cast<std::size_t>(hashOf(std::as_bytes(std::span(part->tiles))));
}

}  // namespace snip::recorder
