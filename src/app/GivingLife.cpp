#include "app/GivingLife.h"

#include "theme/Look.h"

#include <algorithm>

namespace snip::app {

void GivingLife::couldNotStart() noexcept { isOver_ = hasFailed_ = true; }

void GivingLife::shared(bool isGiven, Time now) noexcept { overAt_ = now + (isGiven ? Afterwards : Time(0)); }

void GivingLife::openedWith(Answer answer, Time now) noexcept {
    overAt_ = now + (answer == Answer::Chosen ? Afterwards : Time(0));
    hasFailed_ = answer == Answer::Failed;
}

GivingLife::Todo GivingLife::look(const Seen& seen, Time now) noexcept {
    if (isOver_) {
        return {};
    }
    if (overAt_) {
        isOver_ = now >= *overAt_;
        return {};
    }
    switch (to_) {
        case To::Share: return lookAfterSharing(seen, now);
        case To::Print: return lookAfterPrinting(seen, now);
        default: return {};  // that window says itself when it is closed
    }
}

GivingLife::Todo GivingLife::lookAfterSharing(const Seen& seen, Time now) noexcept {
    hasCome_ = hasCome_ || seen.isSharingInFront;
    // Once it has gone, the keys are with the clear window again, where nobody could see what they do. Windows doesn't
    // always tell that it was closed: not if that was before it had asked for the picture.
    constexpr int LooksUntilGone = 10;
    looksInFront_ = hasCome_ && seen.isClearInFront ? looksInFront_ + 1 : 0;
    const bool hasGone = looksInFront_ >= LooksUntilGone;
    if (hasGone) {
        looksInFront_ = 0;
        if (!isTargetChosen_) {
            overAt_ = now + Afterwards;
            return {.givesKeysBack = true};
        }
    }
    isOver_ = now - began_ > (isAsked_ || hasCome_ ? LongestShare : LongestUntilAsked);
    hasFailed_ = isOver_ && !isAsked_ && !hasCome_;
    return {.givesKeysBack = hasGone};
}

// It tells nobody when it is done.
GivingLife::Todo GivingLife::lookAfterPrinting(const Seen& seen, Time now) noexcept {
    bool isNew = false;
    if (seen.others > 0) {
        isNew = !isPrinting_;
        isPrinting_ = true;
        seenAt_ = now;
    }
    isOver_ = now - seenAt_ > Afterwards;
    return {.comesForward = isNew};
}

Rect roomForSharing(const std::optional<Rect>& about, const Rect& work, unsigned dpi) noexcept {
    constexpr int Width = 600;
    constexpr int Height = 640;
    const int width = std::min(look::scaled(Width, dpi), work.width());
    const int height = std::min(look::scaled(Height, dpi), work.height());
    const Rect& middle = about ? *about : work;
    const int left = std::clamp((middle.left + middle.right - width) / 2, work.left, work.right - width);
    const int top = std::clamp((middle.top + middle.bottom - height) / 2, work.top, work.bottom - height);
    return {left, top, left + width, top + height};
}

}  // namespace snip::app
