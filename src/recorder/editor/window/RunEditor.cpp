#include "recorder/editor/window/RunEditor.h"

#include "app/Session.h"
#include "app/Shell.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/SharedRecording.h"
#include "recorder/editor/window/EditorWindow.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace snip::recorder::editor {
namespace {

constexpr DWORD LongestStartMs = 5000;  // for an editor that is only just starting

// Nothing if there is an editor for the recording already, which comes to the front then. It can't be
// found while it is only just starting, and one that has ended keeps its place for a moment longer.
std::optional<app::OnlyOne> beTheOnlyOne(std::uint64_t recording, const std::wstring& apart) {
    for (const ULONGLONG end = GetTickCount64() + LongestStartMs;; Sleep(20)) {
        app::OnlyOne only(L"SnippingEditor" + editorName(recording, apart));
        if (only.isFirst()) {
            return only;
        }
        if (showEditor(recording, apart) || GetTickCount64() >= end) {
            return std::nullopt;
        }
    }
}

// What startWith() has handed over.
Recording openRecording(const std::vector<std::uint64_t>& handles, const std::filesystem::path& folder) {
    const auto open = [&](std::size_t i) { return handleFrom(i < handles.size() ? handles[i] : 0); };
    Recording recording = openShared(open(0).get(), open(1).get(), folder);
    if (handles.size() > 2) {
        openEdited(recording, open(2).get(), open(3).get());
    }
    return recording;
}

SaveDesk::Offer offer(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes) {
    try {
        const auto shared = std::make_shared<const SharedRecording>(shareEdited(recorded, edited, gifBytes));
        return {.edited = {.pictures = numberOf(shared->pictures.get()), .list = numberOf(shared->list.get())}, .open = shared};
    } catch (const std::exception&) {
        return {};  // the GIF is worth saving all the same
    }
}

}  // namespace

int runEditor(const StartOrder& order, const app::Setup& setup) {
    const std::wstring& apart = setup.places.apart;
    const auto only = beTheOnlyOne(order.recording, apart);
    if (!only) {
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
    const Recording recording = openRecording(order.handles, folder);
    window.emplace(EditorWindow::Setup{.recording = recording,
                                       .newFile = [folder] { return std::make_shared<EditedGif>(folder); },
                                       .offer = std::bind_front(offer, recording.clip),
                                       .unseen = setup.places.isTest},
                   link);
    const app::Session session({.away = [](bool) {}, .ending = [&window] { window->windowsEnds(); }},
                               editorName(order.recording, apart));
    window->run();
    // The app has the GIF. What the editor still has open are files that go with it.
    controls::Controls::endProcess(0);
}

}  // namespace snip::recorder::editor
