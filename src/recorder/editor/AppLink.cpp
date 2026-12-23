#include "recorder/editor/AppLink.h"

#include <system_error>
#include <utility>

namespace snip::recorder::editor {

EditedGif::EditedGif(const std::filesystem::path& folder)
    : path_(unfinishedGifIn(folder)), file_(std::in_place, path_) {
    file_->goWithTheApp(true);
}

EditedGif::~EditedGif() {
    if (!isGiven_) {
        file_.reset();
        guard_.reset();
        std::error_code ignored;  // the name is ours alone, so it can only be gone already
        std::filesystem::remove(path_, ignored);
    }
}

std::wstring EditedGif::close() {
    file_->goWithTheApp(false);
    file_.reset();
    // Others can read and move it, but nobody can write, which is how leftovers are told apart.
    guard_.reset(CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, nullptr));
    return path_.wstring();
}

void EditedGif::giveAway() noexcept {
    isGiven_ = true;
    guard_.reset();
}

AppLink::AppLink(std::uint64_t recording, std::function<bool(const link::Message&)> heard, std::function<void()> startApp,
                 const std::wstring& apart)
    : link_(link::Role::Editor,
            [recording, heard = std::move(heard)](const link::Message& message, HWND) {
                return message.recording == recording && heard(message);
            },
            editorName(recording, apart)),
      startApp_(std::move(startApp)),
      apart_(apart) {}

bool AppLink::isThere() { return link::Link::find(link::Role::App, apart_) != nullptr; }

bool AppLink::send(const link::Message& message) {
    const HWND app = link::Link::find(link::Role::App, apart_);
    return app && link_.send(app, message);
}

std::wstring editorName(std::uint64_t recording, const std::wstring& apart) {
    return apart + L"-" + std::to_wstring(recording);
}

bool showEditor(std::uint64_t recording, const std::wstring& apart, DWORD longestMs) {
    for (const ULONGLONG end = GetTickCount64() + longestMs;; Sleep(20)) {
        if (const HWND editor = link::Link::find(link::Role::Editor, editorName(recording, apart))) {
            link::Link::letComeForward(editor);
            if (link::Link::tell(editor, {.what = link::Message::What::ShowEditor, .recording = recording})) {
                return true;
            }
        }
        if (GetTickCount64() >= end) {
            return false;
        }
    }
}

Handle openEditor(const Recording& recording, const SharedRecording* edited, const std::filesystem::path& program,
                  const std::vector<std::wstring>& words, const std::wstring& apart) {
    return showEditor(recording.number, apart) ? Handle{} : startWith(share(recording), edited, program, words);
}

}  // namespace snip::recorder::editor
