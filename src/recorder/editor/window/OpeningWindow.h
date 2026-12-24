#pragma once

#include "controls/ControlsWindow.h"
#include "recorder/editor/GifClip.h"
#include "recorder/editor/window/WantedAgain.h"
#include "recorder/editor/window/Xaml.h"
#include "win/Handle.h"

#include <chrono>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace snip::recorder::editor {

// The editor's window while a GIF is read whose recorded pictures are gone. It shows the first frame as
// soon as that is there. The editor then takes over the same window.
class OpeningWindow {
public:
    // Needs controls::Controls on this thread. New pictures go into a file of their own in `folder`.
    OpeningWindow(const controls::ControlsWindow::Options& options, std::filesystem::path gif, const std::filesystem::path& folder);
    ~OpeningWindow();
    OpeningWindow(const OpeningWindow&) = delete;
    OpeningWindow& operator=(const OpeningWindow&) = delete;

    // Until all of it is read. Nothing if the person has closed the window before, as after it said that
    // the GIF can't be opened.
    [[nodiscard]] std::optional<GifClip> run();
    // Edit was pressed again. False if the person has closed it.
    [[nodiscard]] bool bringForward();
    // Once run() is done.
    [[nodiscard]] std::unique_ptr<controls::ControlsWindow> handOver();

    // For tests.
    [[nodiscard]] const controls::ControlsWindow& window() const noexcept { return *window_; }

private:
    void read(const std::stop_token& stop);
    void showFirst();
    void place();
    void say(const std::wstring& words, bool isBusy);

    std::filesystem::path gif_;
    std::filesystem::path folder_;
    std::unique_ptr<controls::ControlsWindow> window_;
    WantedAgain wantedAgain_;
    xaml::Controls::Grid content_;
    xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};

    std::mutex mutex_;  // for the next four
    std::shared_ptr<const Image> first_;
    std::optional<GifClip> clip_;
    std::exception_ptr failure_;
    bool isDone_ = false;

    Handle changed_;       // something of that is new
    std::jthread reader_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder::editor
