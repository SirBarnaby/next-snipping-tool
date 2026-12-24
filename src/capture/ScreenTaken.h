#pragma once

#include <windows.h>

#include <system_error>

namespace snip::capture {

// The screen shows something else than the person's desktop for now, so nothing of it can be read.
class ScreenTaken : public std::system_error {
public:
    explicit ScreenTaken(bool isLocked)
        : std::system_error(ERROR_ACCESS_DENIED, std::system_category(), "reading a desktop that isn't shown"), isLocked_(isLocked) {}

    // The PC is locked. Otherwise Windows asks for an administrator, which is over in a moment.
    [[nodiscard]] bool isLocked() const noexcept { return isLocked_; }

private:
    bool isLocked_;
};

}  // namespace snip::capture
