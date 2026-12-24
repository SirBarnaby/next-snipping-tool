#pragma once

#include "core/Image.h"
#include "core/Saving.h"
#include "win/Worker.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace snip::app {

// Small pictures of snips and GIFs, for a menu. They are made on a thread of their own, so a menu
// only waits for those that are missing, and not for long.
class SmallPictures {
public:
    using Read = std::function<std::shared_ptr<const Image>()>;

    // Takes the place of the one before. `read` is called on the other thread, and may find nothing.
    void make(SnipNumber snip, Read read);
    // Whether it is there or on its way. One that couldn't be read is there, as null.
    [[nodiscard]] bool has(SnipNumber snip) const;
    void wait(std::chrono::milliseconds longest);
    [[nodiscard]] std::shared_ptr<const Image> find(SnipNumber snip) const;

private:
    struct Small {
        std::shared_ptr<const Image> picture;
        int onTheirWay = 0;
    };

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::map<SnipNumber, Small> all_;
    std::size_t onTheirWay_ = 0;
    Worker worker_;  // goes first
};

// So that it fits into a menu at any scaling. One that is small already stays as it is.
[[nodiscard]] Image smallPicture(const Image& picture);

}  // namespace snip::app
