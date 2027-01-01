#pragma once

#include "core/Rect.h"
#include "core/StartOrder.h"
#include "win/Clock.h"

#include <cstddef>
#include <optional>

namespace snip::app {

// What the process that hands a picture to other programs knows about Windows' own window, and when it is over. That
// window tells little, so somebody looks at the screen a few times a second and says here what is there.
class GivingLife {
public:
    using To = StartOrder::Give::To;

    static constexpr Time LookEvery = std::chrono::milliseconds(100);
    // Windows' window for sharing comes after less than a second. If it doesn't, something is wrong with it.
    static constexpr Time LongestUntilAsked = std::chrono::seconds(15);
    // Someone may still choose where to send it, but not all day.
    static constexpr Time LongestShare = std::chrono::minutes(30);
    // What Windows does after its window has gone, such as printing, or starting the app that was chosen, is done in
    // this process too. Nor may it end while another app still reads the picture.
    static constexpr Time Afterwards = std::chrono::seconds(60);

    GivingLife(To to, Time now) noexcept : to_(to), began_(now), seenAt_(now) {}

    // ---- What happens
    void couldNotStart() noexcept;
    void askedForPicture() noexcept { isAsked_ = true; }
    void targetChosen() noexcept { isTargetChosen_ = true; }  // in the window for sharing
    void shared(bool isGiven, Time now) noexcept;
    enum class Answer { Chosen, Canceled, Failed };
    void openedWith(Answer answer, Time now) noexcept;
    void endWanted() noexcept { isOver_ = isEnding_ = true; }  // by setup, which waits

    // ---- What is there
    struct Seen {
        bool isClearInFront = false;    // the owner of Windows' window, of which nothing is to be seen
        bool isSharingInFront = false;  // Windows' window for sharing, as far as anybody can tell
        std::size_t others = 0;         // windows of this process besides the clear one, such as "Print Pictures"
    };
    struct Todo {
        bool givesKeysBack = false;  // to the window that had them before
        bool comesForward = false;   // what Windows has just opened in this process
    };
    [[nodiscard]] Todo look(const Seen& seen, Time now) noexcept;

    [[nodiscard]] bool isOver() const noexcept { return isOver_; }
    // The person has to be told, unless setup waits for the end of this process.
    [[nodiscard]] bool hasToTell() const noexcept { return hasFailed_ && !isEnding_; }
    [[nodiscard]] bool hasFailed() const noexcept { return hasFailed_; }

private:
    [[nodiscard]] Todo lookAfterSharing(const Seen& seen, Time now) noexcept;
    [[nodiscard]] Todo lookAfterPrinting(const Seen& seen, Time now) noexcept;

    To to_;
    Time began_;
    Time seenAt_;
    std::optional<Time> overAt_;
    bool isOver_ = false;
    bool hasFailed_ = false;
    bool isEnding_ = false;
    bool isAsked_ = false;
    bool isTargetChosen_ = false;
    bool hasCome_ = false;
    bool isPrinting_ = false;
    int looksInFront_ = 0;
};

// Where the clear window lies. Windows' window for sharing comes in the middle of it and is never larger. `about` is the
// window that all of this is about, or nothing for a card or a pin, and `work` what the taskbar leaves of its screen.
[[nodiscard]] Rect roomForSharing(const std::optional<Rect>& about, const Rect& work, unsigned dpi) noexcept;

}  // namespace snip::app
