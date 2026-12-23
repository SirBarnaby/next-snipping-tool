#include "recorder/editor/AppLink.h"

#include <system_error>
#include <utility>

namespace snip::recorder::editor {
namespace {

// Each editor has a name of its own, so that the app reaches the right one.
std::wstring nameOf(std::uint64_t recording, const std::wstring& apart) {
    return apart + L"-" + std::to_wstring(recording);
}

}  // namespace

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

AppLink::AppLink(std::uint64_t recording, std::function<bool(const link::Message&)> heard, Command app,
                 const std::wstring& apart)
    : link_(link::Role::Editor,
            [recording, heard = std::move(heard)](const link::Message& message, HWND) {
                return message.recording == recording && heard(message);
            },
            nameOf(recording, apart)),
      app_(std::move(app)),
      apart_(apart) {}

bool AppLink::isThere() { return link::Link::find(link::Role::App, apart_) != nullptr; }

bool AppLink::send(const link::Message& message) {
    const HWND app = link::Link::find(link::Role::App, apart_);
    return app && link_.send(app, message);
}

void AppLink::start() {
    std::wstring command = commandLine(app_);
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    // If this fails, the app doesn't come, and that is noticed anyway.
    if (CreateProcessW(app_.front().c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                       &started)) {
        const Handle thread(started.hThread);
        const Handle process(started.hProcess);
    }
}

Editors::Editors(std::filesystem::path program, std::vector<std::wstring> arguments, std::filesystem::path folder,
                 std::wstring apart)
    : program_(std::move(program)), arguments_(std::move(arguments)), apart_(std::move(apart)) {
    arguments_.push_back(folder.wstring());
}

void Editors::open(const Recording& recording, const link::Link& app) {
    forgetClosed();
    const auto known = open_.find(recording.number);
    if (known == open_.end()) {
        open_.emplace(recording.number, startWith(share(recording), program_, arguments_));
        return;
    }
    // If it can't be reached yet, it is about to appear.
    if (const HWND editor = link::Link::find(link::Role::Editor, nameOf(recording.number, apart_))) {
        link::Link::letComeForward(editor);
        (void)app.send(editor, {.what = link::Message::What::ShowEditor, .recording = recording.number});
    }
}

std::size_t Editors::count() {
    forgetClosed();
    return open_.size();
}

void Editors::forgetClosed() {
    std::erase_if(open_, [](const auto& each) { return WaitForSingleObject(each.second.get(), 0) == WAIT_OBJECT_0; });
}

}  // namespace snip::recorder::editor
