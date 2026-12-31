#include "core/Hints.h"

namespace snip {

namespace {

constexpr std::uint32_t bit(Hint hint) noexcept { return static_cast<std::uint32_t>(hint); }

// Whoever has used the app before knows how to take a snip and what is on its card.
constexpr std::uint32_t OldNews = bit(Hint::Welcome) | bit(Hint::FirstSnip) | bit(Hint::FirstPin);

// Whether there is what it speaks of.
bool isTrue(Hint hint, const Settings& settings) noexcept {
    switch (hint) {
        case Hint::Welcome: return settings.takeKeys.isOn;
        case Hint::FirstSnip: return settings.previewPin && settings.previewDraw;
        case Hint::Folder: return settings.folderButton;
        default: return true;
    }
}

}  // namespace

Hints::Hints(std::optional<std::uint32_t> seen) noexcept : seen_(seen.value_or(OldNews)) {}

bool Hints::wants(Hint hint, const Settings& settings) const noexcept {
    return settings.hints && (seen_ & bit(hint)) == 0 && isTrue(hint, settings);
}

void Hints::shown(Hint hint, bool wasLong) noexcept {
    if (wasLong || ++glimpses_ >= Glimpses) {
        done(hint);
    }
}

void Hints::settingsChanged(const Settings& before, const Settings& after) noexcept {
    Settings onlyThis = before;
    onlyThis.hints = true;
    if (!before.hints && after == onlyThis) {
        seen_ = bit(Hint::Welcome);
        glimpses_ = 0;
    }
}

void Hints::snipTaken(Time now) noexcept {
    inARow_ = inARow_ > 0 && now - lastSnip_ <= Between ? inARow_ + 1 : 1;
    lastSnip_ = now;
}

std::optional<Hints::Time> Hints::seriesUntil() const noexcept {
    return inARow_ >= InARow ? std::optional(lastSnip_ + Between) : std::nullopt;
}

}  // namespace snip
