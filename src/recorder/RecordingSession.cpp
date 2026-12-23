#include "recorder/RecordingSession.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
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
      area_(request.area),
      events_(std::make_shared<const Events>(std::move(events))),
      pictures_(std::move(device)),
      pointers_(request.area),
      window_([this](NoticeWindow::Notice notice) { hear(notice); }),
      threads_(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), workInTheBackground),
      gif_(request.folder) {
    auto store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(area_.width()),
                                                static_cast<std::uint32_t>(area_.height()),
                                                std::make_unique<FileBlocks>(request.folder));
    recorder_ = std::make_unique<Recorder>(
        Recorder::Setup{.store = std::move(store),
                        .showsPointer = request.showsPointer,
                        .step = request.step,
                        .redraw = capture.screen().redraw,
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
                   [this](const Clip& clip, const std::exception_ptr& failure) {
                       report([events = events_, clip, failure] { events->kept(clip, failure); });
                   },
               .written =
                   [this](const std::exception_ptr& failure) {
                       report([events = events_, failure] { events->written(failure); });
                   }});
    watchScreen();
}

RecordingSession::~RecordingSession() {
    leaveScreen();
    gif_.keeps = !recorder_->isCanceled();
}

void RecordingSession::watchScreen() {
    awake_.emplace();
    following_.emplace(capture_.follow(*this));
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

void RecordingSession::cancel(Time pressed) {
    recorder_->cancel(pressed);
    leaveScreen();
}

void RecordingSession::takeBackCancel() { recorder_->takeBackCancel(); }

Recorder::Rescue RecordingSession::rescue(std::chrono::milliseconds longest) { return recorder_->rescue(longest); }

void RecordingSession::take(const capture::Frame& frame) noexcept {
    try {
        const bool changed = frame.pictureChanged && std::ranges::any_of(frame.changed, [this](const Rect& where) {
            return !where.intersected(area_).empty();
        });
        std::optional<Time> appeared;
        Recorder::ReadPicture read;
        if (changed) {
            appeared = frame.picture->appeared;
            read = [this, picture = frame.picture](Image reuse) {
                return pictures_.read(*picture, area_, std::move(reuse));
            };
        }
        recorder_->look(appeared, pointers_.placeOf(frame.pointer), std::move(read));
    } catch (...) {  // no memory
        recorder_->fail(std::current_exception());
    }
}

void RecordingSession::lost(capture::Loss loss) noexcept {
    if (loss == capture::Loss::Graphics) {
        recorder_->fail(std::make_exception_ptr(std::runtime_error("the graphics chip was reset")));
    } else {
        recorder_->lose();
    }
}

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

// The capture can't go on with another size, and in another place the area shows something else.
bool RecordingSession::screenIsTheSame() const {
    const capture::Screen& before = capture_.screen();
    try {
        return std::ranges::any_of(capture::findScreens(), [&](const capture::Screen& screen) {
            return screen.name == before.name && screen.area == before.area && screen.turned == before.turned;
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
