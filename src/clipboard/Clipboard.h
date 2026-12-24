#pragma once

#include "clipboard/Board.h"

#include <windows.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace snip::clipboard {

// Puts snips on the clipboard so that they paste as a picture into any program and as a file into
// File Explorer.
//
// The picture is there for real at once, so not even a crash can take it away. The file is still
// being written then and is only promised. As soon as it is ready the promise becomes real.
class Clipboard : public Board {
public:
    // Called on the clipboard's own thread, and must be quick. `worked` is false if another
    // program kept the clipboard to itself all the time.
    using Copied = std::function<void(SnipNumber snip, bool worked)>;

    explicit Clipboard(Copied copied);
    // Makes good on what is still promised, if the file comes within a moment.
    ~Clipboard() override;
    Clipboard(const Clipboard&) = delete;
    Clipboard& operator=(const Clipboard&) = delete;

    // From any thread. None of these waits.
    void copy(SnipNumber snip, std::shared_ptr<const Image> picture) override;
    void copyFile(SnipNumber snip, std::wstring path) override;
    void fileReady(SnipNumber snip, std::wstring path) override;
    void noFile(SnipNumber snip) override;
    void copyText(std::wstring words, std::function<void(bool worked)> done = {}) override;

    [[nodiscard]] std::optional<SnipNumber> holds() const override;
    [[nodiscard]] std::wstring file() const override;
    [[nodiscard]] std::uint32_t changes() const override { return GetClipboardSequenceNumber(); }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void run(std::promise<void> started) noexcept;
    void hand(std::function<void()> work);
    void work();

    void put(SnipNumber snip, const Image* picture, const std::wstring& file);
    [[nodiscard]] bool tryToPut(SnipNumber snip, const Image* picture, const std::wstring& file);
    void keepPromise(SnipNumber snip);
    void renderFile();
    [[nodiscard]] bool open(SnipNumber snip);
    [[nodiscard]] std::optional<std::wstring> waitForFile(SnipNumber snip);

    Copied copied_;
    HWND window_ = nullptr;
    bool isWriting_ = false;  // only on the thread
    bool fileIsReal_ = false;
    bool isPacked_ = false;  // the PNG itself is there too

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> work_;
    std::optional<SnipNumber> current_;
    SnipNumber newest_ = 0;
    std::map<SnipNumber, std::wstring> files_;  // empty if there will be none

    std::thread thread_;
};

}  // namespace snip::clipboard
