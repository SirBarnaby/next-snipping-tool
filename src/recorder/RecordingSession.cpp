#include "recorder/RecordingSession.h"

#include "capture/ScreenTaken.h"
#include "win/PcLock.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace snip::recorder {
namespace {

// The follower sees another size or place too, but not that the screen is gone, and nothing while
// the recording is paused.
bool isStillThere(const capture::Screen& screen) {
    try {
        return std::ranges::any_of(capture::findScreens(), [&screen](const capture::Screen& each) {
            return each.name == screen.name && each.area == screen.area && each.turn == screen.turn;
        });
    } catch (const std::exception&) {
        return false;
    }
}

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

void readTiles(capture::PictureReader& reader, const capture::ScreenPicture& picture, const Rect& part, Patch& tiles) {
    std::vector<Rect> areas;
    for (const Area& each : tiles.tiles().areas()) {
        areas.push_back(asRect(each).moved(part.left, part.top));
    }
    try {
        reader.read(picture, areas, [&](const Rect& area, const std::byte* rows, std::size_t stride) {
            tiles.fill(asArea(area.moved(-part.left, -part.top)), rows, stride);
        });
    } catch (const capture::ScreenTaken&) {
        throw Recorder::NotShown();  // if it is because the PC is locked, that ends the recording by itself
    }
}

ScreenSource sourceFrom(const capture::Screens::One& screen) {
    return {.screen = screen.screen,
            .follow = [capture = screen.capture](capture::Follower& follower) -> std::shared_ptr<void> {
                return std::make_shared<capture::ScreenCapture::Following>(capture->follow(follower));
            },
            // Only one thread reads.
            .read = [reader = std::make_shared<capture::PictureReader>(screen.device)](
                        const capture::ScreenPicture& picture, const Rect& part, Patch& tiles) { readTiles(*reader, picture, part, tiles); },
            .isLocked = isPcLocked,
            .isThere = [there = screen.screen] { return isStillThere(there); },
            .lookAgain = [capture = screen.capture](const capture::Follower& follower) { capture->lookAgain(follower); }};
}

RecordingSession::RecordingSession(ScreenSource source, const Request& request, Events events)
    : source_(std::move(source)),
      area_(request.area),
      events_(std::make_shared<const Events>(std::move(events))),
      window_([this](NoticeWindow::Notice notice) { hear(notice); }),
      threads_(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), [this] { background_.join(); }),
      gif_(request.folder) {
    const Rect part = partOfPicture(request.area, source_.screen.area);
    auto store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(part.width()),
                                                static_cast<std::uint32_t>(part.height()),
                                                std::make_unique<FileBlocks>(request.folder));
    recorder_ = std::make_unique<Recorder>(
        Recorder::Setup{.store = std::move(store),
                        .showsPointer = request.showsPointer,
                        .step = request.step,
                        .redraw = source_.screen.redraw,
                        .now = [this] { return Recorder::Moment{.time = now(), .asleep = sleepClock_.asleep()}; },
                        .prepareWriting = [this] { background_.join(); },
                        .prepareKeeping = workBeforeOthers},
        *gif_.file, threads_,
        Events{.ended =
                   [this](RecordingEnd reason) {
                       background_.hurry(true);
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
    follower_ = makeFollower(part);
    watchScreen();
}

std::unique_ptr<ScreenFollower> RecordingSession::makeFollower(const Rect& part) {
    return std::make_unique<ScreenFollower>(
        *recorder_, part, source_.screen.area,
        // Its own, because a picture of the screen from before may still be being read after a move.
        [this, read = source_.read](const capture::ScreenPicture& picture, const Rect& what, Patch& tiles) {
            read(picture, what, tiles);
            keepFirst(tiles);
        },
        source_.isLocked);
}

RecordingSession::~RecordingSession() {
    leaveScreen();
    gif_.keeps = !recorder_->isCanceled();
}

void RecordingSession::watchScreen() {
    awake_.emplace();
    following_ = source_.follow(*follower_);
}

void RecordingSession::leaveScreen() noexcept {
    following_.reset();
    awake_.reset();
}

void RecordingSession::moveTo(const Rect& area, std::optional<ScreenSource> screen) {
    const Rect part = partOfPicture(area, (screen ? *screen : source_).screen.area);
    if (area.width() != area_.width() || area.height() != area_.height()) {
        throw std::invalid_argument("The recorded area can't get another size");
    }
    area_ = area;
    if (!screen) {
        follower_->moveTo(part);
        if (following_ && source_.lookAgain) {
            source_.lookAgain(*follower_);
        }
        return;
    }
    const bool isFollowing = following_ != nullptr;
    following_.reset();
    source_ = *std::move(screen);
    recorder_->setRedraw(source_.screen.redraw);
    follower_ = makeFollower(part);
    if (!withoutPointer_.empty()) {
        leaveOutPointerIn(source_.screen.area);  // it says nothing about this screen
    }
    if (isFollowing) {
        following_ = source_.follow(*follower_);
    }
}

void RecordingSession::leaveOutPointerIn(const Rect& where) {
    withoutPointer_ = where;
    follower_->leaveOutPointerIn(where);
}

// While paused nobody follows the screen, so a pause costs nothing, however long it is.
void RecordingSession::pause(Time pressed) {
    recorder_->pause(pressed);
    leaveScreen();
}

void RecordingSession::resume() {
    recorder_->resume();
    if (!following_ && !recorder_->ending()) {
        watchScreen();
    }
}

void RecordingSession::stop(Time pressed) {
    background_.hurry(true);  // from now on somebody waits for the GIF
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
        background_.hurry(true);
        recorder_->takeBackCancel();
    }
}

Recorder::Rescue RecordingSession::rescue(std::chrono::milliseconds longest) {
    background_.hurry(true);
    return recorder_->rescue(longest);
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
            if (!source_.isThere()) {
                recorder_->endUnseen(RecordingEnd::ScreenChanged);
            }
            break;
    }
}

void RecordingSession::report(std::function<void()> tell) {
    {
        const std::scoped_lock lock(mutex_);
        reports_.push_back(std::move(tell));
    }
    window_.call();
}

// For the card, which shows it before the GIF is ready, and also after Cancel.
void RecordingSession::keepFirst(const Patch& tiles) {
    const std::scoped_lock lock(mutex_);
    if (!still_) {
        still_ = std::make_shared<const Image>(tiles.toImage());  // the first one is always whole
    }
}

std::shared_ptr<const Image> RecordingSession::still() {
    const std::scoped_lock lock(mutex_);
    return still_;
}

bool RecordingSession::tellNext() {
    std::function<void()> tell;
    {
        const std::scoped_lock lock(mutex_);
        if (reports_.empty()) {
            return false;
        }
        tell = std::move(reports_.front());
        reports_.pop_front();
    }
    tell();
    return true;  // the session may be gone
}

}  // namespace snip::recorder
