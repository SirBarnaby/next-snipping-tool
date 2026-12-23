#pragma once

#include "capture/ScreenCapture.h"

#include <memory>
#include <mutex>
#include <vector>

namespace snip::capture {

// The one capture of each screen, for everyone who wants pictures of it. Windows allows no second
// one. For any thread.
class Screens {
public:
    struct One {
        Screen screen;
        graphics::Device device;
        std::shared_ptr<ScreenCapture> capture;  // null for a turned screen, which only GDI can read
    };

    // Those that are there now. One that has stayed as it was stays the same, so whoever follows it
    // goes on.
    [[nodiscard]] std::vector<One> look();
    // As they were at the last look, which costs nothing. Look again after WM_DISPLAYCHANGE.
    [[nodiscard]] std::vector<One> known();

private:
    std::mutex mutex_;
    std::vector<One> all_;
    bool hasLooked_ = false;
};

}  // namespace snip::capture
