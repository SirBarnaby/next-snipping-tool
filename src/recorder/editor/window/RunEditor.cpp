#include "recorder/editor/window/RunEditor.h"

#include "app/Session.h"
#include "core/OwnFiles.h"
#include "app/Shell.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/SharedRecording.h"
#include "recorder/editor/window/EditorWindow.h"
#include "recorder/editor/window/OpeningWindow.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace snip::recorder::editor {
namespace {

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
    const std::wstring name = editorName(order.recording, apart);
    // If Edit was pressed twice, the first editor comes to the front.
    const ULONGLONG started = GetTickCount64();
    int told = 0;
    const app::OnlyOne only(L"SnippingEditor" + name, [&] {
        const bool isTold = showEditor(order.recording, apart);
        told += isTold ? 1 : 0;
        return isTold;
    });
    if (!only.isFirst()) {
        return 1000 + told * 10000 + static_cast<int>(GetTickCount64() - started) / 10;
    }
    const std::filesystem::path folder = std::filesystem::path(setup.places.ownFolder) / RecordingsFolder;
    std::filesystem::create_directories(folder);
    const controls::Controls controls;
    std::optional<OpeningWindow> opening;  // only for a GIF whose recorded pictures are gone
    std::optional<EditorWindow> window;
    AppLink link(
        order.recording,
        [&window, &opening](const link::Message& message) {
            if (window) {
                return window->hear(message);
            }
            const bool isWanted = message.what == link::Message::What::ShowEditor;
            return opening && (!isWanted || opening->bringForward());
        },
        [&setup] { (void)setup.startSelf(QuietWord); }, apart);
    EditorWindow::Setup editor{.recording = {},
                               .newFile = [folder] { return std::make_shared<EditedGif>(folder); },
                               .file = order.gif.file,
                               .unseen = setup.places.isTest};
    std::unique_ptr<controls::ControlsWindow> shown;
    if (order.gif.file.empty()) {
        editor.recording = openRecording(order.handles, folder);
        editor.offer = std::bind_front(offer, editor.recording.clip);
    } else {
        const auto& saved = order.gif.saved;
        opening.emplace(EditorWindow::options(saved.place, setup.places.isTest), order.gif.file, folder);
        auto gif = opening->run();
        if (!gif) {
            controls::Controls::endProcess(0);  // it was closed, and nothing had been changed
        }
        // Of one that breaks off only a part is here, and that must never go over the file. Without
        // its stamp it counts as another file, and the new one gets a name beside it.
        editor.recording = {.clip = std::move(gif->clip),
                            .edited = std::nullopt,
                            .gifBytes = gif->bytes,
                            .number = order.recording,
                            .saved = {.place = saved.place, .stamp = gif->isWhole ? saved.stamp : 0}};
        shown = opening->handOver();
    }
    window.emplace(editor, link, std::move(shown));
    opening.reset();
    const app::Session session({.away = [](bool) {}, .ending = [&window] { window->windowsEnds(); }}, name);
    window->run();
    // The app has the GIF. What the editor still has open are files that go with it.
    controls::Controls::endProcess(0);
}

}  // namespace snip::recorder::editor
