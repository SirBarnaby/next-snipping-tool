#pragma once

#include "core/Rect.h"

#include <chrono>
#include <cstdint>
#include <optional>

namespace snip {

// How long the preview stays. Its time stands still while the pointer is on it, while the next
// snip is chosen and while nobody is at the PC.
class PreviewStay {
public:
    using Time = std::chrono::milliseconds;  // of any clock that never jumps

    // A new card, or the one that is there with something new on it. Its time starts again.
    void show(Time now, Time stay, bool staysOpen) noexcept;
    void close() noexcept { isOpen_ = false; }

    void setPointedAt(Time now, bool pointedAt) noexcept { set(now, isPointedAt_, pointedAt); }
    void setSnipping(Time now, bool snipping) noexcept { set(now, isSnipping_, snipping); }
    void setAway(Time now, bool away) noexcept { set(now, isAway_, away); }
    // A window for the same snip is open, and the preview is in its way.
    void setAside(Time now, bool aside) noexcept { set(now, isAside_, aside); }

    [[nodiscard]] bool isOpen() const noexcept { return isOpen_; }
    // It hides while a snip is chosen, so that it never covers what is to be snipped.
    [[nodiscard]] bool isAside() const noexcept { return isAside_; }
    [[nodiscard]] bool isVisible() const noexcept { return isOpen_ && !isSnipping_ && !isAside_; }
    // How long it still has, or nothing while its time stands still.
    [[nodiscard]] std::optional<Time> left(Time now) const noexcept;

private:
    [[nodiscard]] bool runs() const noexcept {
        return isOpen_ && !staysOpen_ && !isPointedAt_ && !isSnipping_ && !isAway_ && !isAside_;
    }
    void set(Time now, bool& what, bool value) noexcept;

    bool isOpen_ = false;
    bool staysOpen_ = false;
    bool isPointedAt_ = false;
    bool isSnipping_ = false;
    bool isAway_ = false;
    bool isAside_ = false;
    Time left_{};   // when it last began to run
    Time since_{};  // when that was
};

// What a press on the preview turns into. To the right it is swiped away, as Windows' own
// notifications are. In any other direction the file is dragged out.
class PreviewPress {
public:
    enum class Kind { Click, Swipe, DragOut };

    PreviewPress(Point at, int slack) noexcept : start_(at), slack_(slack) {}

    // Once it has become something it stays that.
    Kind moveTo(Point at) noexcept;
    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    // How far the preview follows the pointer. Never to the left, where nothing waits.
    [[nodiscard]] int offset() const noexcept;
    // Whether letting go here takes it away.
    [[nodiscard]] bool isFarEnough(int width) const noexcept { return offset() * 3 > width; }

private:
    Point start_;
    Point now_ = start_;
    int slack_;  // a hand is never quite still
    Kind kind_ = Kind::Click;
};

// How a preview goes: to the right, faster and faster, and fading, as Windows' own notifications do.
struct PreviewLeaving {
    static constexpr PreviewStay::Time Lasts{167};
    int offset = 0;             // from where it stood
    std::uint8_t opacity = 255;
};
// `since` is when it began. Nothing once it is over.
[[nodiscard]] std::optional<PreviewLeaving> previewLeaving(PreviewStay::Time since, PreviewStay::Time now, int width) noexcept;

// Lower right in the part of the screen that the taskbar leaves free. If `other` is in the way, it
// goes above that, or beside it where there is no room above.
[[nodiscard]] Rect placePreview(const Rect& workArea, int width, int height, int fromEdge, const Rect& other = {}) noexcept;

}  // namespace snip
