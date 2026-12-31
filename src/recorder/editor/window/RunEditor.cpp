#include "recorder/editor/window/RunEditor.h"

#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/Clipboard.h"
#include "core/FileNames.h"
#include "core/OwnFiles.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/SharedRecording.h"
#include "recorder/editor/window/EditorWindow.h"
#include "recorder/editor/window/OpeningWindow.h"
#include "settings/SettingsStore.h"
#include "text/Text.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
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

SaveDesk::Offer offer(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes, const std::vector<std::uint64_t>& frameBytes) {
    try {
        const auto shared = std::make_shared<const SharedRecording>(shareEdited(recorded, edited, gifBytes, frameBytes));
        return {.edited = {.pictures = numberOf(shared->pictures.get()), .list = numberOf(shared->list.get())}, .open = shared};
    } catch (const std::exception&) {
        return {};  // the GIF is worth saving all the same
    }
}

// Windows' own window for files, beginning where the GIF is, or where something was saved last.
std::optional<std::wstring> choosePlace(const app::Setup& setup, HWND owner, FileKind kind, const std::wstring& place, const std::wstring& stem) {
    const std::wstring last = SettingsStore(setup.places.registry).loadFolders().lastUsed;
    const std::wstring folder = !place.empty() ? folderOf(place) : last.empty() ? setup.places.usualFolder.path : last;
    if (setup.places.isTest) {  // nobody is there who could choose
        return folder + L"\\" + stem + (kind == FileKind::Gif ? L".gif" : L".png");
    }
    return app::pickPlace(owner, kind, folder, stem);
}

// What a file is called if nobody says otherwise.
std::wstring stemFor(const std::wstring& place) {
    return place.empty() ? FileNames{}.next(FileKind::Gif, files::Moment::now().wall) : std::filesystem::path(place).stem().wstring();
}

void savePicture(const std::wstring& file, const Image& picture) {
    const std::vector<std::byte> bytes = files::toPng(picture);
    const files::Moment now = files::Moment::now();
    const DWORD error = files::stampOf(file) != 0 ? files::writeOver(file, bytes, now.fileTime, files::writeNew).error : files::writeNew(file, bytes);
    if (error != ERROR_SUCCESS) {
        throw std::system_error(static_cast<int>(error), std::system_category(), "saving a frame");
    }
}

EditorWindow::Doors doorsOf(const app::Setup& setup) {
    return {.hasFolder = [&setup] { return !SettingsStore(setup.places.registry).loadFolders().chosen.empty(); },
            .choosePlace = [&setup](HWND owner, const std::wstring& place) { return choosePlace(setup, owner, FileKind::Gif, place, stemFor(place)); },
            .saveFrame = [&setup](HWND owner, const std::wstring& place, std::size_t frame, const Image& picture) {
                const std::wstring stem = text(Text::FrameFile, {stemFor(place), std::to_wstring(frame + 1)});
                std::optional<std::wstring> file = choosePlace(setup, owner, FileKind::Snip, place, stem);
                if (file) {
                    savePicture(*file, picture);
                }
                return file;
            },
            .copyWords = [&setup, clipboard = std::shared_ptr<clipboard::Clipboard>()](const std::wstring& words) mutable {
                if (setup.places.isTest) {
                    return;  // the clipboard belongs to whoever sits there
                }
                if (!clipboard) {
                    clipboard = std::make_shared<clipboard::Clipboard>([](SnipNumber, bool) {});
                }
                clipboard->copyText(words);
            }};
}

}  // namespace

int runEditor(const StartOrder& order, const app::Setup& setup) {
    const std::wstring& apart = setup.places.apart;
    const std::wstring name = editorName(order.recording, apart);
    // If Edit was pressed twice, the first editor comes to the front.
    const app::OnlyOne only(L"SnippingEditor" + name, [&] { return showEditor(order.recording, apart); });
    if (!only.isFirst()) {
        return 0;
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
                               .doors = doorsOf(setup),
                               .file = order.gif.file,
                               .unseen = setup.places.isTest};
    std::unique_ptr<controls::ControlsWindow> shown;
    if (order.gif.file.empty()) {
        editor.recording = openRecording(order.handles, folder);
        editor.offer = std::bind_front(offer, editor.recording.clip);
    } else {
        opening.emplace(EditorWindow::options(order.gif.saved.place, setup.places.isTest), order.gif.file, folder);
        auto gif = opening->run();
        if (!gif) {
            controls::Controls::endProcess(0);  // it was closed, and nothing had been changed
        }
        editor.isPart = !gif->isWhole;
        editor.recording = {.clip = std::move(gif->clip),
                            .edited = std::nullopt,
                            .gifBytes = gif->bytes,
                            .number = order.recording,
                            .saved = order.gif.saved};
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
