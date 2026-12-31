#pragma once

#include "capture/ScreenCapture.h"
#include "capture/Screens.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "recorder/Background.h"
#include "recorder/Hundredths.h"
#include "recorder/KeepAwake.h"
#include "recorder/NoticeWindow.h"
#include "recorder/Recorder.h"
#include "recorder/RecordingFiles.h"
#include "recorder/ScreenFollower.h"
#include "recorder/SleepClock.h"
#include "recorder/gif/EncodingThreads.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace snip::recorder {

// Where the pictures of a recording come from. A test makes them up.
struct ScreenSource {
    capture::Screen screen;
    // Until what it returns is gone.
    std::function<std::shared_ptr<void>(capture::Follower& follower)> follow;
    ScreenFollower::ReadPart read;
    std::function<bool()> isLocked;  // the PC
    std::function<bool()> isThere;   // the screen, with the same size and in the same place
    // The follower gets the picture that shows once more. See ScreenCapture.
    std::function<void(const capture::Follower& follower)> lookAgain = {};
};
// Reads tiles of a part of a picture from the graphics chip, and nothing between them. Throws
// Recorder::NotShown while the screen shows something that isn't the person's desktop.
void readTiles(capture::PictureReader& reader, const capture::ScreenPicture& picture, const Rect& part, Patch& tiles);
// A real one.
[[nodiscard]] ScreenSource sourceFrom(const capture::Screens::One& screen);

// Records a part of the screen, from when it is made until it is stopped or something else ends
// it. While nobody records there is none, and so no thread, timer or memory of the recorder.
//
// For one thread, which needs a message loop. Only rescue() is for others.
class RecordingSession {
public:
    struct Request {
        Rect area;  // on the desktop that spans all screens
        Hundredths step{0};
        bool showsPointer = true;
        std::filesystem::path folder;  // for the pictures, and for the GIF while it is made
    };

    // They come on the thread that made the session, one at a time. The session may be destroyed
    // in there. They must not throw.
    using Events = Recorder::Events;

    // Throws std::system_error if there is no room for the files, and std::invalid_argument if the
    // area isn't on that screen.
    RecordingSession(ScreenSource source, const Request& request, Events events);
    // Doesn't wait for the GIF. That of a canceled recording is deleted.
    ~RecordingSession();
    RecordingSession(const RecordingSession&) = delete;
    RecordingSession& operator=(const RecordingSession&) = delete;

    // `pressed` is the moment the person did it, not the one when we got to know.
    void pause(Time pressed);
    void resume();
    void stop(Time pressed);
    void cancel(Time pressed);
    void takeBackCancel();

    // From now on it records that area, which has the same size and is all on that screen, or on the one
    // from before if none is given. Throws std::invalid_argument otherwise.
    void moveTo(const Rect& area, std::optional<ScreenSource> screen = {});
    // The screen that it records from.
    [[nodiscard]] const Rect& screen() const noexcept { return source_.screen.area; }

    // See ScreenFollower. After a move to another screen that is all of it, until somebody says where.
    void leaveOutPointerIn(const Rect& where);

    // See Recorder. The session must stay until this has answered, so whoever calls it and
    // whoever destroys the session need a lock of their own.
    [[nodiscard]] Recorder::Rescue rescue(std::chrono::milliseconds longest);

    // Where the GIF is made. Once `kept` and `written` have come and the session is gone, it can
    // be renamed.
    [[nodiscard]] const std::filesystem::path& file() const noexcept { return gif_.path; }
    // How far the GIF is, and how large.
    [[nodiscard]] Recorder::Progress progress() { return recorder_->progress(); }
    [[nodiscard]] std::uint64_t bytes() const noexcept { return gif_.file->size(); }
    // See RecordingPipeline.
    [[nodiscard]] std::vector<std::uint64_t> frameBytes() { return recorder_->frameBytes(); }
    // The first picture, without the pointer. Null until there is one.
    [[nodiscard]] std::shared_ptr<const Image> still();
    // Why it is over. Nothing while it goes on.
    [[nodiscard]] std::optional<RecordingEnd> ending() { return recorder_->ending(); }
    [[nodiscard]] bool isCanceled() { return recorder_->isCanceled(); }
    [[nodiscard]] Recorder::Effort effort() { return recorder_->effort(); }

    // Reports the next event, for a thread that handles no messages any more. False if there is
    // none.
    bool tellNext();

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

    [[nodiscard]] std::unique_ptr<ScreenFollower> makeFollower(const Rect& part);
    void watchScreen();
    void leaveScreen() noexcept;
    void hear(NoticeWindow::Notice notice);
    void report(std::function<void()> tell);
    void keepFirst(const Patch& tiles);

    ScreenSource source_;  // with the screen as it was at the start, or when the area came there
    Rect area_;
    Rect withoutPointer_;
    std::shared_ptr<const Events> events_;
    SleepClock sleepClock_;

    std::mutex mutex_;
    std::shared_ptr<const Image> still_;
    std::deque<std::function<void()>> reports_;  // on their way to the thread of the session

    // They go from the last to the first: nothing comes from the screen any more, then the
    // recorder ends, and after it what its threads use.
    NoticeWindow window_;
    BackgroundThreads background_;
    gif::EncodingThreads threads_;
    OwnGif gif_;
    std::unique_ptr<ScreenFollower> follower_;
    std::unique_ptr<Recorder> recorder_;
    std::optional<KeepAwake> awake_;
    std::shared_ptr<void> following_;
};

}  // namespace snip::recorder
