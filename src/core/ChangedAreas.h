#pragma once

#include "core/Rect.h"

#include <cstddef>
#include <span>
#include <vector>

namespace snip {

// Where a picture differs from the one before. May name more than really changed, never less.
class ChangedAreas {
public:
    // More areas than this are put together into one, so a long wait can't pile them up.
    static constexpr std::size_t Most = 64;

    void add(const Rect& area) {
        if (area.empty()) {
            return;
        }
        if (areas_.size() < Most) {
            areas_.push_back(area);
            return;
        }
        Rect all = area;
        for (const Rect& known : areas_) {
            all = all.united(known);
        }
        areas_.assign(1, all);
    }

    void add(std::span<const Rect> areas) {
        for (const Rect& area : areas) {
            add(area);
        }
    }

    void clear() noexcept { areas_.clear(); }

    [[nodiscard]] std::span<const Rect> areas() const noexcept { return areas_; }

    [[nodiscard]] bool touch(const Rect& area) const noexcept {
        return std::ranges::any_of(areas_, [&](const Rect& known) { return !known.intersected(area).empty(); });
    }

private:
    std::vector<Rect> areas_;
};

}  // namespace snip
