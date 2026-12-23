#pragma once

#include "core/Shortcut.h"

#include <windows.h>

#include <functional>
#include <optional>

namespace snip::keys {

// Hears every key while someone chooses a shortcut, from when it is made until it is gone. Belongs
// to the thread that makes it, which must handle its messages, or the keyboard waits.
class KeyChooser {
public:
    // What was pressed, or nothing for Esc. Called while Windows waits for the key, so it may only
    // pass it on, and must not end the chooser itself.
    using Heard = std::function<void(std::optional<Shortcut> keys)>;

    explicit KeyChooser(Heard heard);
    ~KeyChooser();
    KeyChooser(const KeyChooser&) = delete;
    KeyChooser& operator=(const KeyChooser&) = delete;

private:
    static LRESULT CALLBACK onKey(int code, WPARAM message, LPARAM data) noexcept;

    Heard heard_;
    NewKeys keys_;
    HHOOK hook_ = nullptr;
};

}  // namespace snip::keys
