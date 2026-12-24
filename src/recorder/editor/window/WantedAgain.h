#pragma once

#include <windows.h>

#include <optional>

namespace snip::recorder::editor {

// When Edit was last pressed for a window that was there. A click on X from before that can still wait
// to be handled, because what the app asks comes first. It doesn't count any more, or the window would
// go right after the app has heard that it is there.
class WantedAgain {
public:
    void note() noexcept { at_ = GetTickCount(); }
    // Whether that was after the message that is being handled was made, as far as Windows' clock can tell.
    [[nodiscard]] bool isSinceThisMessage() const noexcept {
        return at_ && static_cast<LONG>(static_cast<DWORD>(GetMessageTime()) - *at_) <= 0;
    }

private:
    std::optional<DWORD> at_;
};

}  // namespace snip::recorder::editor
