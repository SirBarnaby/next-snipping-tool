#include "app/RecorderSide.h"

#include "recorder/editor/AppLink.h"
#include "text/Text.h"

#include <utility>

namespace snip::app {

namespace {

using recorder::RecordingEnd;
using recorder::Recordings;

// For the second line of its card. Nothing if somebody asked it to end.
std::wstring whyItEnded(RecordingEnd reason) {
    switch (reason) {
        case RecordingEnd::Asked: return {};
        case RecordingEnd::Locked: return std::wstring(text(Text::StoppedLocked));
        case RecordingEnd::Slept: return std::wstring(text(Text::StoppedAsleep));
        case RecordingEnd::ScreenChanged: return std::wstring(text(Text::StoppedScreenChanged));
        case RecordingEnd::DiskFull: return std::wstring(text(Text::StoppedDiskFull));
        case RecordingEnd::Restarted: return std::wstring(text(Text::StoppedRestarted));
        default: return std::wstring(text(Text::StoppedEarly));
    }
}

Text whatHappened(Recordings::NoGif what) {
    switch (what) {
        case Recordings::NoGif::NotStarted: return Text::CouldNotRecord;
        case Recordings::NoGif::NothingRecorded: return Text::NothingRecorded;
        default: return Text::CouldNotFinishGif;
    }
}

}  // namespace

Recordings::Events recorderEvents(std::function<App&()> app) {
    return {.changed = [app] { app().recorderChanged(); },
            .barMoved = [app](const Rect& place) { app().setRecordingBar(place); },
            .stopped =
                [app](std::uint64_t number, std::shared_ptr<const Image> still, const Rect& where, RecordingEnd reason) {
                    (void)app().gifStopped(number, std::move(still), where, whyItEnded(reason));
                },
            .finished = [app](std::uint64_t number, const std::filesystem::path& file) { app().gifFinished(number, file.wstring()); },
            .failed =
                [app](std::uint64_t number, Recordings::NoGif what, std::optional<SaveFailure> why) {
                    app().gifFailed(number, noticeCard(whatHappened(what), why));
                },
            .canceled =
                [app](std::uint64_t number, std::shared_ptr<const Image> still, const Rect& where) {
                    app().recordingCanceled(number, std::move(still), where);
                },
            .found =
                [app](std::uint64_t number, const std::filesystem::path& file, std::shared_ptr<const Image> still) {
                    app().gifFound(number, file.wstring(), std::move(still), std::wstring(text(Text::StoppedClosed)));
                }};
}

App::Doors::Recorder recorderDoors(std::function<Recordings*()> recordings,
                                   std::function<void(std::uint64_t recording, Handle editor)> opened,
                                   std::function<Handle(const std::wstring& words)> startSelf, std::wstring apart) {
    return {.canEdit = [recordings](std::uint64_t number) { return recordings()->canEdit(number); },
            .openEditor =
                [recordings, opened](std::uint64_t number, const SavedFile& saved) {
                    opened(number, recordings()->openEditor(number, saved));
                },
            .openFile =
                [opened, startSelf = std::move(startSelf), apart = std::move(apart)](std::uint64_t number, const StartOrder::Gif& gif) {
                    opened(number, recorder::editor::showEditor(number, apart) ? Handle{} : startSelf(wordsFor(number, gif)));
                },
            .takeEdited =
                [recordings](std::uint64_t number, HWND from, const link::Message::Edited& edited) {
                    return recordings()->takeEdited(number, from, edited);
                },
            .setHides = [recordings](std::uint64_t number, bool hides) { recordings()->setHides(number, hides); },
            .release = [recordings](std::uint64_t number) { recordings()->release(number); },
            .keep = [recordings](std::uint64_t number) { return recordings()->keep(number); },
            .bytesOf = [recordings](std::uint64_t number) { return recordings()->bytesOf(number); },
            .freeBytes = [recordings] { return recordings()->freeBytes(); },
            .undoCancel = [recordings](std::uint64_t number) { (void)recordings()->undoCancel(number); },
            .forgetCanceled = [recordings](std::uint64_t number) { recordings()->forgetCanceled(number); },
            .trayLines =
                [recordings] {
                    const Recordings* const all = recordings();
                    return all ? all->trayLines() : std::vector<TrayItem>{};
                },
            .trayChosen = [recordings](int line) { recordings()->trayChosen(line); }};
}

}  // namespace snip::app
