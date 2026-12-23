#include "app/Program.h"

#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/Clipboard.h"
#include "settings/SettingsWindow.h"

#include <ole2.h>

#include <map>
#include <memory>

namespace snip::app {

namespace {

using link::Link;
using link::Message;
using link::Role;

constexpr DWORD LongestStartMs = 5000;  // for another process of ours that is only just starting

struct Ole {
    Ole() { require(OleInitialize(nullptr), "OleInitialize"); }
    ~Ole() { OleUninitialize(); }
    Ole(const Ole&) = delete;
    Ole& operator=(const Ole&) = delete;
};

// Brings the window of another of our processes to the front. It may have been started only just
// now, so this waits a little for it.
bool bringForward(Role role, const std::wstring& apart, DWORD longestMs) {
    for (const ULONGLONG end = GetTickCount64() + longestMs;; Sleep(20)) {
        if (HWND const there = Link::find(role, apart)) {
            Link::letComeForward(there);
            if (Link::tell(there, {.what = Message::What::ComeForward})) {
                return true;
            }
        }
        if (GetTickCount64() >= end) {
            return false;
        }
    }
}

void openSettings(const Setup& setup) {
    if (!bringForward(Role::Settings, setup.places.apart, 0)) {
        (void)setup.startSelf(SettingsWord);
    }
}

// The editors that are open. Each is a process, and one that ends by a fault can't say so.
class Editors {
public:
    using Ended = std::function<void(std::uint64_t recording, bool crashed)>;
    // Called on a thread of Windows' own.
    explicit Editors(Ended ended) : ended_(std::move(ended)) {}
    ~Editors() {
        for (const auto& each : open_) {
            stopWaiting(*each);
        }
    }
    Editors(const Editors&) = delete;
    Editors& operator=(const Editors&) = delete;

    void add(std::uint64_t recording, Handle process) {
        std::erase_if(open_, [](const auto& each) {
            const bool isOver = WaitForSingleObject(each->process.get(), 0) == WAIT_OBJECT_0;
            if (isOver) {
                stopWaiting(*each);
            }
            return isOver;
        });
        auto editor = std::make_unique<Open>(Open{.recording = recording, .process = std::move(process), .ended = &ended_});
        if (!RegisterWaitForSingleObject(&editor->wait, editor->process.get(), onEnd, editor.get(), INFINITE,
                                         WT_EXECUTEONLYONCE)) {
            throwLastError("waiting for an editor");
        }
        open_.push_back(std::move(editor));
    }

private:
    struct Open {
        std::uint64_t recording;
        Handle process;
        const Ended* ended;
        HANDLE wait = nullptr;
    };

    static void CALLBACK onEnd(void* data, BOOLEAN) {
        const Open& editor = *static_cast<const Open*>(data);
        DWORD code = 0;
        GetExitCodeProcess(editor.process.get(), &code);
        (*editor.ended)(editor.recording, code != 0);
    }
    // Also waits for a call that is under way.
    static void stopWaiting(const Open& editor) noexcept { UnregisterWaitEx(editor.wait, INVALID_HANDLE_VALUE); }

    Ended ended_;
    std::vector<std::unique_ptr<Open>> open_;
};

int runApp(const StartOrder& order, const Setup& setup) {
    const OnlyOne only(L"SnippingApp" + setup.places.apart);
    if (!only.isFirst()) {
        // It runs already. Someone who starts it by hand wants to see its settings.
        if (!order.isQuiet) {
            (void)bringForward(Role::App, setup.places.apart, LongestStartMs);
        }
        return 0;
    }
    if (!setup.places.isTest) {
        // After a fault Windows starts it again, unless that happens in its first minute. After
        // a restart of the PC the switch for signing in decides.
        RegisterApplicationRestart(QuietWord, RESTART_NO_REBOOT);
    }

    const Ole ole;
    std::unique_ptr<App> app;
    Editors editors([&app](std::uint64_t recording, bool crashed) {
        app->later([&app, recording, crashed] { app->editorEnded(recording, crashed); });
    });
    app = std::make_unique<App>(
        setup.places,
        App::Doors{.pickFolder = []() -> std::optional<Folder> {
                       const auto path = pickFolder(nullptr);
                       return path ? std::optional(Folder{.path = *path, .name = folderName(*path)}) : std::nullopt;
                   },
                   .openFolder = openFolder,
                   .openSettings = [&setup] { openSettings(setup); },
                   .startSnip = [] {},
                   .openEditor =
                       [&setup, &editors](std::uint64_t recording) {
                           if (Handle process = setup.startSelf(EditorWord + (L" " + std::to_wstring(recording)))) {
                               editors.add(recording, std::move(process));
                           }
                       },
                   .draw = [](SnipNumber) {},
                   .pin = [](SnipNumber) {},
                   .end = [&app] { app->close(); }});
    const Session session({.away = [&app](bool away) { app->setAway(away); }, .ending = [&app] { app->finish(); }},
                          setup.places.apart);
    if (!order.isQuiet) {
        openSettings(setup);
    }
    app->run();
    return 0;
}

int runSettings(const Setup& setup) {
    const OnlyOne only(L"SnippingSettings" + setup.places.apart);
    if (!only.isFirst()) {
        (void)bringForward(Role::Settings, setup.places.apart, LongestStartMs);
        return 0;
    }
    const controls::Controls controls;
    const SignIn signIn(setup.signIn);
    std::unique_ptr<clipboard::Clipboard> clipboard;  // only once something is copied
    std::unique_ptr<SettingsWindow> window;
    window = std::make_unique<SettingsWindow>(
        SettingsWindow::Doors{.pickFolder = [&window] { return pickFolder(window->window().window()); },
                              .startsAtSignIn = [&signIn] { return signIn.isOn(); },
                              .startAtSignIn = [&signIn](bool on) { signIn.set(on); },
                              .copyDetails =
                                  [&clipboard](const std::wstring& details) {
                                      if (!clipboard) {
                                          clipboard = std::make_unique<clipboard::Clipboard>([](SnipNumber, bool) {});
                                      }
                                      clipboard->copyText(details);
                                  },
                              .gifPage = {}},
        setup.places.registry, controls::ControlsWindow::Options{.unseen = setup.places.isTest});
    const Link link(
        Role::Settings,
        [&window](const Message& message, HWND) {
            if (message.what != Message::What::ComeForward) {
                return false;
            }
            window->window().bringForward();
            return true;
        },
        setup.places.apart);
    window->window().show();
    window->window().run();
    return 0;
}

}  // namespace

Setup usualSetup() {
    return {.places = {.ownFolder = ownFolder(), .usualFolder = screenshotsFolder()},
            .signIn = L"Software\\Microsoft\\Windows\\CurrentVersion",
            .startSelf = startSelf};
}

int run(const StartOrder& order, const Setup& setup) {
    switch (order.as) {
        case StartOrder::As::App: return runApp(order, setup);
        case StartOrder::As::Settings: return runSettings(setup);
        default: return 0;  // the recorder brings the editor
    }
}

}  // namespace snip::app
