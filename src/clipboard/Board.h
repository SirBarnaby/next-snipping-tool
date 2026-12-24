#pragma once

#include "core/Image.h"
#include "core/Saving.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace snip::clipboard {

// What the app needs of the clipboard. Clipboard is the real one, and a test has its own, so that
// nothing touches what the person at the PC has copied.
class Board {
public:
    Board() = default;
    Board(const Board&) = delete;
    Board& operator=(const Board&) = delete;
    virtual ~Board() = default;

    // Each of these two is answered once, in order: whether it worked.
    virtual void copy(SnipNumber snip, std::shared_ptr<const Image> picture) = 0;
    // A GIF goes there as a file only. As a picture it would paste as a still.
    virtual void copyFile(SnipNumber snip, std::wstring path) = 0;

    // `done` is called once, from any thread: whether it worked.
    virtual void copyText(std::wstring words, std::function<void(bool worked)> done) = 0;

    // Called from any thread once a snip or GIF isn't on the clipboard any more, because something
    // else is. Set it before the first copy.
    void whenLost(std::function<void()> lost) { lost_ = std::move(lost); }

    // The snip's file is closed and has its final name. It must stay as long as holds() names
    // the snip.
    virtual void fileReady(SnipNumber snip, std::wstring path) = 0;
    virtual void noFile(SnipNumber snip) = 0;

    // Which snip or GIF is on the clipboard now. Nothing once anyone has copied something else.
    [[nodiscard]] virtual std::optional<SnipNumber> holds() const = 0;
    // The file that is named there, or nothing.
    [[nodiscard]] virtual std::wstring file() const = 0;
    // Another number whenever anyone has copied something.
    [[nodiscard]] virtual std::uint32_t changes() const = 0;

protected:
    void tellLost() const {
        if (lost_) {
            lost_();
        }
    }

private:
    std::function<void()> lost_;
};

}  // namespace snip::clipboard
