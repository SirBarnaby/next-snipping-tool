#include "recorder/editor/window/Edit.h"

#include "app/Session.h"
#include "app/Shell.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/SharedRecording.h"
#include "recorder/editor/window/EditorWindow.h"

#include <memory>
#include <optional>

namespace snip::recorder::editor {
namespace {

constexpr DWORD LongestStartMs = 5000;  // for an editor that is only just starting

// Edit was pressed twice, before the first editor could be found.
void showTheOther(std::uint64_t recording, const std::wstring& apart) {
    for (const ULONGLONG end = GetTickCount64() + LongestStartMs; GetTickCount64() < end; Sleep(20)) {
        if (showEditor(recording, apart)) {
            return;
        }
    }
}

}  // namespace

int edit(const StartOrder& order, const app::Setup& setup) {
    const std::wstring& apart = setup.places.apart;
    const std::wstring name = apart + L"-" + std::to_wstring(order.recording);
    const app::OnlyOne only(L"SnippingEditor" + name);
    if (!only.isFirst()) {
        showTheOther(order.recording, apart);
        return 0;
    }
    const std::filesystem::path folder = std::filesystem::path(setup.places.ownFolder) / L"Recordings";
    std::filesystem::create_directories(folder);
    const controls::Controls controls;
    std::optional<EditorWindow> window;
    AppLink link(
        order.recording,
        [&window](const link::Message& message) {
            if (window) {
                window->hear(message);
            }
            return window.has_value();
        },
        [&setup] { (void)setup.startSelf(QuietWord); }, apart);
    window.emplace(
        EditorWindow::Setup{.recording = openShared(handleFrom(order.pictures).get(), handleFrom(order.list).get(), folder),
                            .newFile = [folder] { return std::make_shared<EditedGif>(folder); },
                            .unseen = setup.places.isTest},
        link);
    const app::Session session({.away = [](bool) {}, .ending = [&window] { window->life().windowsEnds(); }}, name);
    window->run();
    return 0;
}

}  // namespace snip::recorder::editor
