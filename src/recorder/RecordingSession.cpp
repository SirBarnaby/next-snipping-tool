#include "recorder/RecordingSession.h"

#include <algorithm>
#include <exception>
#include <system_error>
#include <thread>
#include <utility>

namespace snip::recorder {
namespace {

// The GIF can wait, whatever else runs on the PC can't.
void workInTheBackground() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

}  // namespace

RecordingSession::OwnGif::OwnGif(const std::filesystem::path& folder)
    : path(unfinishedGifIn(folder)), file(std::in_place, path) {}

RecordingSession::OwnGif::~OwnGif() {
    const bool isEmpty = file->size() == 0;
    file.reset();
    if (!keeps || isEmpty) {
        std::error_code ignored;  // the name is ours alone, so it can only be gone already
        std::filesystem::remove(path, ignored);
    }
}

RecordingSession::RecordingSession(capture::ScreenCapture& capture, graphics::Device device, const Request& request,
                                   Events events)
    : capture_(capture),
      screen_(capture.screen()),
      events_(std::make_shared<const Events>(std::move(events))),
      pictures_(std::move(device)),
      window_([this](NoticeWindow::Notice notice) { hear(notice); }),
      threads_(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), workInTheBackground),
      gif_(request.folder) {
    const Rect part = partOfPicture(request.area, screen_.area);
    auto store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(part.width()),
                                                static_cast<std::uint32_t>(part.height()),
                                                std::make_unique<FileBlocks>(request.folder));
    recorder_ = std::make_unique<Recorder>(
        Recorder::Setup{.store = std::move(store),
                        .showsPointer = request.showsPointer,
                        .step = request.step,
                        .redraw = screen_.redraw,
                        .now = [this] { return Recorder::Moment{.time = now(), .asleep = sleepClock_.asleep()}; },
                        .prepareWriting = workInTheBackground},
        *gif_.file, threads_,
        Events{.ended =
                   [this](RecordingEnd reason) {
                       report([this, events = events_, reason] {
                           leaveScreen();
                           events->ended(reason);
                       });
                   },
               .kept =
                   [this](Clip clip, const std::exception_ptr& failure) {
                       // Shared, because a long recording has a long list of frames.
                       auto shared = std::make_shared<Clip>(std::move(clip));
                       report([events = events_, shared = std::move(shared), failure] {
                           events->kept(std::move(*shared), failure);
                       });
                   },
               .written =
                   [this](const std::exception_ptr& failure) {
                       report([events = events_, failure] { events->written(failure); });
                   }});
    follower_ = std::make_unique<ScreenFollower>(
        *recorder_, part, screen_.area,
        [this](const capture::ScreenPicture& picture, const Rect& what, Image reuse) {
            return pictures_.read(picture, what, std::move(reuse));
        },
        isPcLocked);
    watchScreen();
}

RecordingSession::~RecordingSession() {
    leaveScreen();
    gif_.keeps = !recorder_->isCanceled();
}

void RecordingSession::watchScreen() {
    awake_.emplace();
    following_.emplace(capture_.follow(*follower_));
}

void RecordingSession::leaveScreen() noexcept {
    following_.reset();
    awake_.reset();
}

// While paused nobody follows the screen, so a pause costs nothing, however long it is.
void RecordingSession::pause(Time pressed) {
    recorder_->pause(pressed);
    leaveScreen();
}

void RecordingSession::resume() {
    recorder_->resume();
    if (!following_ && !recorder_->isOver()) {
        watchScreen();
    }
}

void RecordingSession::stop(Time pressed) {
    recorder_->stop(pressed);
    leaveScreen();
}

// Whatever happens to the app before the card with Undo goes, nothing of it may turn up later.
void RecordingSession::cancel(Time pressed) {
    recorder_->cancel(pressed);
    leaveScreen();
    if (recorder_->isCanceled()) {
        gif_.file->goWithTheApp(true);
    }
}

void RecordingSession::takeBackCancel() {
    if (recorder_->isCanceled()) {
        gif_.file->goWithTheApp(false);
        recorder_->takeBackCancel();
    }
}

Recorder::Rescue RecordingSession::rescue(std::chrono::milliseconds longest) { return recorder_->rescue(longest); }

void RecordingSession::hear(NoticeWindow::Notice notice) {
    using Notice = NoticeWindow::Notice;
    switch (notice) {
        case Notice::Called:
            tellNext();  // nothing after this, because the session may be gone
            break;
        case Notice::Locked:
            recorder_->endUnseen(RecordingEnd::Locked);
            break;
        case Notice::Sleeping:
            recorder_->endUnseen(RecordingEnd::Slept);
            break;
        case Notice::ScreensChanged:
            if (!screenIsTheSame()) {
                recorder_->endUnseen(RecordingEnd::ScreenChanged);
            }
            break;
    }
}

// The follower sees another size or place too, but not that the screen is gone, and nothing while
// the recording is paused.
bool RecordingSession::screenIsTheSame() const {
    try {
        return std::ranges::any_of(capture::findScreens(), [this](const capture::Screen& screen) {
            return screen.name == screen_.name && screen.area == screen_.area && screen.turned == screen_.turned;
        });
    } catch (const std::exception&) {
        return false;
    }
}

void RecordingSession::report(std::function<void()> tell) {
    {
        const std::scoped_lock lock(mutex_);
        reports_.push_back(std::move(tell));
    }
    window_.call();
}

void RecordingSession::tellNext() {
    std::function<void()> tell;
    {
        const std::scoped_lock lock(mutex_);
        if (reports_.empty()) {
            return;
        }
        tell = std::move(reports_.front());
        reports_.pop_front();
    }
    tell();
}

}  // namespace snip::recorder
