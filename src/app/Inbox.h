#pragma once

#include <windows.h>

#include <functional>
#include <mutex>
#include <vector>

namespace snip::app {

// Work that other threads hand to the main one. The keyboard, the capture, the file writer and
// the clipboard each have a thread, and everything they report is dealt with in one place, in
// the order in which it came.
class Inbox {
public:
    // Belongs to the thread that makes it, which must handle its window messages.
    Inbox();
    ~Inbox();
    Inbox(const Inbox&) = delete;
    Inbox& operator=(const Inbox&) = delete;

    // From any thread. What is still waiting when the inbox goes is dropped.
    void add(std::function<void()> work);
    // Does at once what is waiting. On its own thread.
    void empty();

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);

    HWND window_ = nullptr;
    std::mutex mutex_;
    std::vector<std::function<void()>> waiting_;
};

}  // namespace snip::app
