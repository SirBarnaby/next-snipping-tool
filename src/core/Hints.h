#pragma once

#include "core/Settings.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>

namespace snip {

// What the app says by itself to someone new. Each of them shows once, when it helps.
enum class Hint : std::uint32_t {
    Welcome = 1,    // after setup: the keys that take a snip
    FirstSnip = 2,  // on its card: that there is more to it
    Folder = 4,     // below the toolbar, after several snips in a row
    FirstPin = 8,   // below it: what the mouse does with it
};

// Which of them somebody has yet to see.
class Hints {
public:
    using Time = std::chrono::nanoseconds;  // by any clock, as long as it is always the same one
    static constexpr int InARow = 3;                             // so many snips are a series
    static constexpr Time Between = std::chrono::minutes(2);     // with no longer than this from one to the next
    static constexpr int Glimpses = 3;                           // of one that somebody was too quick to read

    // `seen` is what was stored. Without it the app was there before it had any hints, and only the one about
    // folders can still be news.
    explicit Hints(std::optional<std::uint32_t> seen) noexcept;

    [[nodiscard]] std::uint32_t seen() const noexcept { return seen_; }  // to be stored
    // Never if hints are off, which they are in the look of Windows, or if what it is about is.
    [[nodiscard]] bool wants(Hint hint, const Settings& settings) const noexcept;
    void done(Hint hint) noexcept { seen_ |= static_cast<std::uint32_t>(hint); }
    // It was there, but maybe not for long enough. After a few times it is done all the same.
    void shown(Hint hint, bool wasLong);
    void startOver() noexcept { seen_ = 0; }  // for someone who has just installed the app
    // Turned on again by hand, all of them show once more. A look that brings back everything doesn't mean that.
    void settingsChanged(const Settings& before, const Settings& after);

    void snipTaken(Time now) noexcept;
    // Whoever starts another snip before then is taking several. Nothing after only a few.
    [[nodiscard]] std::optional<Time> seriesUntil() const noexcept;

private:
    std::uint32_t seen_;
    std::map<Hint, int> glimpses_;
    int inARow_ = 0;
    Time lastSnip_{};
};

}  // namespace snip
