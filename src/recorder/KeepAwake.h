#pragma once

#include "win/Handle.h"

namespace snip::recorder {

// Keeps the display and the PC awake for as long as it exists. If Windows refuses, the recording
// goes on without it.
class KeepAwake {
public:
    KeepAwake() noexcept;
    ~KeepAwake();
    KeepAwake(const KeepAwake&) = delete;
    KeepAwake& operator=(const KeepAwake&) = delete;

private:
    Handle request_;
};

}  // namespace snip::recorder
