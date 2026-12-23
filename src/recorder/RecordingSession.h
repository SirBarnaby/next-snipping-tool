#pragma once

#include "capture/ScreenCapture.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "recorder/Hundredths.h"
#include "recorder/KeepAwake.h"
#include "recorder/NoticeWindow.h"
#include "recorder/PointerTracker.h"
#include "recorder/Recorder.h"
#include "recorder/RecordingFiles.h"
#include "recorder/SleepClock.h"
#include "recorder/gif/EncodingThreads.h"

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace snip::recorder {

// Records a part of the screen, from when it is made until it is stopped or something else ends
// it. While nobody records there is none, and so no thread, timer or memory of the recorder.
//
// For one thread, which needs a message loop. Only rescue() is for others.
class RecordingSession final : private capture::Follower {
public:
    struct Request {
        Rect area;  // in pixels of the screen
        Hundredths step{0};
        bool showsPointer = true;
        std::filesystem::path folder;  // for the pictures, and for the GIF while it is made
    };

    // They come on the thread that made the session, one at a time. The session may be destroyed
    // in there. They must not throw.
    using Events = Recorder::Events;

    // The device must be the one that the capture uses. Throws std::system_error if there is no
    // room for the files.
    RecordingSession(capture::ScreenCapture& capture, graphics::Device device, const Request& request,
                     Events events);
    // Doesn't wait for the GIF. That of a canceled recording is deleted.
    ~RecordingSession() override;
    RecordingSession(const RecordingSession&) = delete;
    RecordingSession& operator=(const RecordingSession&) = delete;

    // `pressed` is the moment the person did it, not the one when we got to know.
    void pause(Time pressed);
    void resume();
    void stop(Time pressed);
    void cancel(Time pressed);
    void takeBackCancel();

    // See Recorder. The session must stay until this has answered, so whoever calls it and
    // whoever destroys the session need a lock of their own.
    [[nodiscard]] Recorder::Rescue rescue(std::chrono::milliseconds longest);

    // Where the GIF is made. Once `kept` and `written` have come and the session is gone, it can
    // be renamed.
    [[nodiscard]] const std::filesystem::path& file() const noexcept { return gif_.path; }
    [[nodiscard]] Recorder::Effort effort() { return recorder_->effort(); }

private:
    // The GIF, which is deleted unless it is worth keeping.
    struct OwnGif {
        explicit OwnGif(const std::filesystem::path& folder);
        ~OwnGif();
        OwnGif(const OwnGif&) = delete;
        OwnGif& operator=(const OwnGif&) = delete;

        std::filesystem::path path;
        std::optional<GifFile> file;
        bool keeps = false;
    };

    void take(const capture::Frame& frame) noexcept override;
    void lost(capture::Loss loss) noexcept override;
    [[nodiscard]] Time nextLook(Time now) noexcept override { return recorder_->nextLook(now); }

    void watchScreen();
    void leaveScreen() noexcept;
    void hear(NoticeWindow::Notice notice);
    void report(std::function<void()> tell);
    void tellNext();
    [[nodiscard]] bool screenIsTheSame() const;

    capture::ScreenCapture& capture_;
    Rect area_;
    std::shared_ptr<const Events> events_;
    SleepClock sleepClock_;
    capture::PictureReader pictures_;  // only for the thread that reads
    PointerTracker pointers_;          // only for the capture's thread

    std::mutex mutex_;
    std::deque<std::function<void()>> reports_;  // on their way to the thread of the session

    // They go from the last to the first: nothing comes from the screen any more, then the
    // recorder ends, and after it what the recorder uses.
    NoticeWindow window_;
    gif::EncodingThreads threads_;
    OwnGif gif_;
    std::unique_ptr<Recorder> recorder_;
    std::optional<KeepAwake> awake_;
    std::optional<capture::ScreenCapture::Following> following_;
};

}  // namespace snip::recorder
