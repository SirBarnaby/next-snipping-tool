#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace snip {

// One key going down or up, as Windows tells it before any program gets it.
struct KeyEvent {
    std::uint8_t key = 0;   // Windows' virtual key code
    bool down = false;      // also for each repeat while it is held
    bool extended = false;  // tells the arrow keys from the number pad
    bool numLock = false;
    // Whether these are held now, not counting this key itself.
    bool win = false;
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    std::chrono::milliseconds time{};
};

struct KeyAction {
    enum class Kind {
        Prepare,         // Win+Shift are down, so a snip may follow
        Release,         // no snip followed
        Snip,            // Win+Shift+S
        Folder,          // 0 to 9
        ExplorerFolder,  // E
        Panel,           // Tab
        Toolbar,         // F6
        Close,           // Esc
        Choose,          // Enter or Space
        Left,
        Right,
        Up,
        Down,
        Unused,  // means nothing, but typing must not land in the program underneath
    };
    Kind kind{};
    int folder = 0;  // for Folder

    friend bool operator==(const KeyAction&, const KeyAction&) = default;
};

// Decides which keys are ours. The snip view gets its keys this way and not through the
// keyboard focus, because Windows refuses the focus while a menu is open.
class SnipKeys {
public:
    struct Decision {
        bool take = false;  // nobody else may get this key
        // Send a key that does nothing, or Start opens when Win is let go.
        bool hideFromStart = false;
        std::optional<KeyAction> action;
    };

    struct View {
        // Whether a snip could start at once. If not, the shortcut goes to Windows' own tool,
        // so that pressing it always does something.
        bool ready = false;
        bool open = false;  // an area is being chosen
    };

    [[nodiscard]] Decision hear(const KeyEvent& event, const View& view) noexcept;

    // Forgets which keys are held. For when keys may have been let go unseen, as while locked.
    void forget() noexcept;

private:
    [[nodiscard]] Decision hearModifier(const KeyEvent& event, bool repeat) noexcept;
    // Whether it was already down, so this only repeats it.
    [[nodiscard]] bool isRepeat(const KeyEvent& event) noexcept;

    bool prepared_ = false;
    std::array<bool, 256> held_{};
    std::array<bool, 256> taken_{};
    std::array<std::chrono::milliseconds, 256> lastDown_{};
};

// Notices when the view stops responding. Then every key must go through, so that a fault of
// ours can't lock the keyboard. The view answers each action it is given.
class AnswerWatch {
public:
    static constexpr std::chrono::milliseconds Patience{500};
    // By then the dimmed picture has covered the screen for too long, so the program must go.
    static constexpr std::chrono::milliseconds GivesUp{3000};

    void asked(std::chrono::milliseconds now) noexcept {
        if (asked_++ == seen_) {
            waitingSince_ = now;
        }
    }

    // `answered` is how many actions the view has answered since the start.
    [[nodiscard]] bool isAnswering(std::uint32_t answered, std::chrono::milliseconds now) noexcept {
        return waited(answered, now) < Patience;
    }
    [[nodiscard]] bool isStuck(std::uint32_t answered, std::chrono::milliseconds now) noexcept {
        return waited(answered, now) >= GivesUp;
    }
    [[nodiscard]] bool isWaiting(std::uint32_t answered) const noexcept { return asked_ != answered; }

private:
    [[nodiscard]] std::chrono::milliseconds waited(std::uint32_t answered, std::chrono::milliseconds now) noexcept {
        if (answered != seen_) {
            seen_ = answered;
            waitingSince_ = now;
        }
        return asked_ == seen_ ? std::chrono::milliseconds{} : now - waitingSince_;
    }

    std::uint32_t asked_ = 0;
    std::uint32_t seen_ = 0;
    std::chrono::milliseconds waitingSince_{};
};

}  // namespace snip
