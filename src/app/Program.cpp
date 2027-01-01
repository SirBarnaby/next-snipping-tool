#include "app/Program.h"

#include "app/ChoosePlace.h"
#include "app/Giving.h"
#include "app/HandOver.h"
#include "app/Inbox.h"
#include "app/RecorderSide.h"
#include "app/Removal.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "app/SmallPictures.h"
#include "app/SnipSide.h"
#include "app/Sounds.h"
#include "clipboard/Clipboard.h"
#include "clipboard/MemoryBoard.h"
#include "controls/WindowClass.h"
#include "core/OwnFiles.h"
#include "draw/DrawWindow.h"
#include "reader/TextReader.h"
#include "recorder/gif/GifFrames.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "app/Shortcuts.h"
#include "keys/HotKey.h"
#include "keys/KeyChooser.h"
#include "settings/SettingsWindow.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/Clock.h"
#include "win/Dpi.h"

#include <ole2.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <vector>

namespace snip::app {

namespace {

using link::Link;
using link::Message;
using link::Role;
using view::SnipView;

constexpr DWORD LongestStartMs = 5000;  // for another process of ours that is only just starting

struct Ole {
    Ole() { require(OleInitialize(nullptr), "OleInitialize"); }
    ~Ole() { OleUninitialize(); }
    Ole(const Ole&) = delete;
    Ole& operator=(const Ole&) = delete;
};

// Tells another of our processes, whose window may then come to the front. It may have been
// started only just now, so this waits a little for it.
bool tell(Role role, const std::wstring& apart, DWORD longestMs, const Message& message) {
    for (const ULONGLONG end = GetTickCount64() + longestMs;; Sleep(20)) {
        if (HWND const there = Link::find(role, apart)) {
            Link::letComeForward(there);
            if (Link::tell(there, message)) {
                return true;
            }
        }
        if (GetTickCount64() >= end) {
            return false;
        }
    }
}

// Not one that hangs and is about to end.
bool isAnswering(HWND window) {
    constexpr UINT LongestMs = 500;
    DWORD_PTR unused = 0;
    return window && SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, LongestMs, &unused);
}

bool bringForward(Role role, const std::wstring& apart, DWORD longestMs) {
    return tell(role, apart, longestMs, {.what = Message::What::ComeForward});
}

// Each window for drawing has a name of its own, so that the app reaches the right one.
std::wstring drawingName(const Setup& setup, std::uint64_t taken) {
    return setup.places.apart + L"-snip-" + std::to_wstring(taken);
}

class SettingsDoor {
public:
    explicit SettingsDoor(const Setup& setup) : setup_(setup) {}

    void open() {
        if (bringForward(Role::Settings, setup_.places.apart, 0)) {
            return;
        }
        // Asked for twice in a row, as with an impatient second double click, the first one is only just
        // starting. A second one would wait for that and open again after it was closed. One that answers
        // but doesn't come has just been closed, and then a new one is wanted.
        const bool isStarting = started_ && !Link::find(Role::Settings, setup_.places.apart) && now() - startedAt_ < std::chrono::milliseconds(LongestStartMs) &&
                                WaitForSingleObject(started_.get(), 0) == WAIT_TIMEOUT;
        if (!isStarting) {
            started_ = setup_.startSelf(SettingsWord);
            startedAt_ = now();
        }
    }

private:
    const Setup& setup_;
    Handle started_;
    Time startedAt_{};
};

// The editors that are open. Each is a process, and one that ends by a fault can't say so.
class Editors {
public:
    using Opened = std::function<void(std::uint64_t recording, bool isSnip)>;
    using Ended = std::function<void(std::uint64_t recording, bool wasSnip, bool crashed)>;
    // From any thread: does something on the one that makes this.
    using Later = std::function<void(std::function<void()>)>;
    // `opened` is called once the window can be seen, and `ended` when nothing is held of that process any more.
    Editors(Opened opened, Ended ended, Later later) : opened_(std::move(opened)), ended_(std::move(ended)), later_(std::move(later)) { all_ = this; }
    ~Editors() {
        for (const auto& each : open_) {
            stopWaiting(*each);
        }
        all_ = nullptr;
    }
    Editors(const Editors&) = delete;
    Editors& operator=(const Editors&) = delete;

    void add(std::uint64_t recording, bool isSnip, Handle process) {
        if (!process) {
            // Windows couldn't start it, or it is open already and only came to the front.
            comesForward(recording, isSnip);
            if (isSnip && std::ranges::none_of(open_, [recording](const auto& each) { return each->isSnip && each->recording == recording; })) {
                ended_(recording, true, false);
            }
            return;
        }
        auto editor = std::make_unique<Open>(Open{.recording = recording, .isSnip = isSnip, .process = std::move(process), .later = &later_});
        const DWORD number = GetProcessId(editor->process.get());
        editor->shown.reset(SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, onShown, number, 0, WINEVENT_OUTOFCONTEXT));
        if (!RegisterWaitForSingleObject(&editor->wait, editor->process.get(), onEnd, editor.get(), INFINITE,
                                         WT_EXECUTEONLYONCE)) {
            throwLastError("waiting for an editor");
        }
        open_.push_back(std::move(editor));
    }

    // The card may have come back since, and is in its way again.
    void comesForward(std::uint64_t recording, bool isSnip) const {
        const bool isOpen = std::ranges::any_of(open_, [&](const auto& each) {
            return each->recording == recording && each->isSnip == isSnip && !each->shown && WaitForSingleObject(each->process.get(), 0) == WAIT_TIMEOUT;
        });
        if (isOpen) {
            opened_(recording, isSnip);
        }
    }

private:
    struct Open {
        std::uint64_t recording;
        bool isSnip;
        Handle process;
        const Later* later;
        HANDLE wait = nullptr;
        Owned<HWINEVENTHOOK, UnhookWinEvent> shown = nullptr;  // until its window is there
    };

    // Windows gives this nothing to tell the editors apart by but the window.
    static void CALLBACK onShown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
        wchar_t kind[32]{};
        if (!all_ || object != OBJID_WINDOW || GetClassNameW(window, kind, 32) == 0 || std::wstring_view(kind) != controls::WindowClass) {
            return;
        }
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        for (const auto& each : all_->open_) {
            if (each->shown && GetProcessId(each->process.get()) == process) {
                each->shown.reset();
                all_->opened_(each->recording, each->isSnip);
                return;
            }
        }
    }

    // On a thread of Windows' own.
    static void CALLBACK onEnd(void* data, BOOLEAN) {
        (*static_cast<const Open*>(data)->later)([] {
            if (all_) {
                all_->letGoOfEnded();
            }
        });
    }
    void letGoOfEnded() {
        const auto isOpen = [](const auto& each) { return WaitForSingleObject(each->process.get(), 0) == WAIT_TIMEOUT; };
        const auto firstEnded = std::ranges::stable_partition(open_, isOpen).begin();
        const std::vector<std::unique_ptr<Open>> over(std::make_move_iterator(firstEnded), std::make_move_iterator(open_.end()));
        open_.erase(firstEnded, open_.end());
        for (const auto& each : over) {
            stopWaiting(*each);
            DWORD code = 0;
            GetExitCodeProcess(each->process.get(), &code);
            ended_(each->recording, each->isSnip, code != 0);
        }
    }
    // Also waits for a call that is under way.
    static void stopWaiting(const Open& editor) noexcept { UnregisterWaitEx(editor.wait, INVALID_HANDLE_VALUE); }

    static inline Editors* all_ = nullptr;  // there is one
    Opened opened_;
    Ended ended_;
    Later later_;
    std::vector<std::unique_ptr<Open>> open_;
};

// The screen that all of the area is on. Nothing if it has gone meanwhile.
std::optional<recorder::ScreenSource> sourceAt(const Rect& area, capture::Screens& screens) {
    const auto all = screens.known();
    const auto found = std::ranges::find_if(all, [&](const auto& each) { return each.screen.area.intersected(area) == area; });
    return found == all.end() ? std::nullopt : std::optional(recorder::sourceFrom(*found));
}

void record(const Rect& area, std::optional<recorder::ScreenSource> screen, App& app, recorder::Recordings& recordings) {
    if (!screen) {
        app.gifFailed(0, noticeCard(Text::CouldNotRecord, std::nullopt));
        return;
    }
    const Settings& settings = app.settings();
    (void)recordings.start({.area = area,
                            .showsPointer = settings.gifPointer,
                            .framesPerSecond = settings.gifFramesPerSecond,
                            .stopShortcut = settings.gifKeys.isOn ? keysOf(settings.gifKeys) : std::wstring{},
                            .updatesPerSecond = settings.gifUpdatesPerSecond},
                           *std::move(screen));
}

int runApp(const StartOrder& order, const Setup& setup) {
    if (order.isFromSetup && isElevated()) {
        // Setup was started by an administrator, but the app is for the person. Our other processes
        // couldn't even talk to one with more rights than they have.
        const Ole ole;
        const std::wstring words = std::wstring(order.isNew ? NewWord : UpdatedWord) + (order.isQuiet && order.isNew ? L" " + std::wstring(QuietWord) : L"");
        if (startSelfByExplorer(words)) {
            return 0;
        }
    }
    OnlyOne only(L"SnippingApp" + setup.places.apart, [&] {
        // It runs already. Someone who starts it by hand wants to see its settings.
        const std::wstring& apart = setup.places.apart;
        return !order.folder.empty() ? tell(Role::App, apart, 0, {.what = Message::What::UseFolder, .file = order.folder})
               : order.isQuiet       ? isAnswering(Link::find(Role::App, apart))
                                     : bringForward(Role::App, apart, 0);
    });
    if (!only.isFirst()) {
        return 0;
    }
    if (!setup.places.isTest) {
        // After a fault Windows starts it again, unless that happens in its first minute. After
        // a restart of the PC the switch for signing in decides.
        RegisterApplicationRestart(QuietWord, RESTART_NO_REBOOT);
        // Windows would show a picture of a window that hangs, in place of the one that is taken away.
        DisableProcessWindowsGhosting();
    }

    const Ole ole;
    std::unique_ptr<App> app;
    std::unique_ptr<recorder::Recordings> recordings;  // goes before the app, which its threads talk to
    std::unique_ptr<Session> session;
    capture::Screens screens;
    std::unique_ptr<SnipSide> snips;  // the first to go, since it talks to all the others
    const ExplorerMenu explorerMenu(setup.classes);
    SettingsDoor settings(setup);
    Editors editors([&app](std::uint64_t recording, bool isSnip) { app->editorOpened(recording, isSnip); },
                    [&app](std::uint64_t recording, bool wasSnip, bool crashed) { app->editorEnded(recording, crashed, wasSnip); },
                    [&app](std::function<void()> work) { app->later(std::move(work)); });
    // The same keys start a recording and stop it.
    const auto pressGifKeys = [&recordings, &snips] {
        if (!recordings->stop(now()) && snips) {
            snips->startRecording();
        }
    };
    std::vector<Shortcuts::Action> actions;
    if (!setup.places.isTest) {  // nor may a test take the keys of the person at the PC
        actions = {{&Settings::pinKeys, [&app] { app->pinLast(); }},
                   {&Settings::saveKeys, [&app] { app->saveLast(); }},
                   {&Settings::gifKeys, pressGifKeys}};
    }
    Shortcuts shortcuts(std::move(actions), setup.places.registry);
    clipboard::Board* board = nullptr;  // for a test, which looks into it
    Sounds sounds;
    app = std::make_unique<App>(
        setup.places,
        App::Doors{.pickFolder = []() -> std::optional<Folder> {
                       const DialogOwner owner;
                       const auto path = pickFolder(owner.window());
                       return path ? std::optional(folderAt(*path)) : std::nullopt;
                   },
                   .pickPlace = [&setup](FileKind kind, const std::wstring& place, const std::wstring& stem) -> std::optional<std::wstring> {
                       const DialogOwner owner;
                       // A GIF that moves is only written as what it is.
                       return choosePlace(setup.places, owner.window(), kind, place, stem, kind == FileKind::Snip ? Offers::AllFormats : Offers::OnlyUsual);
                   },
                   .give = [&setup](const StartOrder::Give& give) { return setup.startSelf(wordsFor(give)) != nullptr; },
                   .openFolder = openFolder,
                   .recycle = recycle,
                   .dragOut =
                       [](const std::wstring& path, const Image& picture) {
                           POINT at{};
                           GetCursorPos(&at);
                           const int most = look::scaled(look::DraggedPicture, dpiOf(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST)));
                           dragOut(path, picture.empty() ? Image() : smallPicture(picture, {most, most}));
                       },
                   .showMenu =
                       [&session, &app](POINT at, const auto& lines) {
                           return showMenu(session->window(), at, lines, {.isDark = hasDarkMenus(app->look(), app->look().darkWindows)});
                       },
                   .showInExplorer = [&explorerMenu](bool shown) { explorerMenu.show(shown); },
                   .useShortcuts = [&shortcuts](const Settings& settings) { shortcuts.use(settings); },
                   .changed =
                       [&snips] {
                           if (snips) {
                               snips->appChanged();
                           }
                       },
                   .openSettings = [&settings] { settings.open(); },
                   .play =
                       [&sounds, isTest = setup.places.isTest] {
                           if (!isTest) {
                               sounds.play();
                           }
                       },
                   .startSnip =
                       [&snips] {
                           if (snips) {
                               snips->startSnip();
                           }
                       },
                   .draw =
                       [&setup, &editors](const StartOrder::Snip& snip) {
                           if (bringForward(Role::Editor, drawingName(setup, snip.taken), 0)) {
                               editors.comesForward(snip.taken, true);
                           } else {
                               editors.add(snip.taken, true, setup.startSelf(wordsFor(snip)));
                           }
                       },
                   .end = [&app, &recordings] { recordings->finishAll([&app] { app->close(); }); },
                   .canRead = reader::canRead,
                   .textIn =
                       [](const Image& picture) {
                           const ComHere com;
                           return reader::textIn(picture);
                       },
                   .makeClipboard = [&setup, &board](App::Doors::Copied copied) -> std::unique_ptr<clipboard::Board> {
                       // A test must not touch what the person at the PC has copied.
                       if (setup.places.isTest) {
                           auto made = std::make_unique<clipboard::MemoryBoard>(std::move(copied));
                           board = made.get();
                           return made;
                       }
                       return std::make_unique<clipboard::Clipboard>(std::move(copied));
                   },
                   .recorder = recorderDoors([&recordings] { return recordings.get(); },
                                             [&editors](std::uint64_t recording, Handle editor) {
                                                 editors.add(recording, false, std::move(editor));
                                             },
                                             setup.startSelf, setup.places.apart)});
    std::vector<std::wstring> editorWords = setup.firstWords;
    editorWords.emplace_back(EditorWord);
    recordings = std::make_unique<recorder::Recordings>(
        recorder::Recordings::Setup{.folder = std::filesystem::path(setup.places.ownFolder) / RecordingsFolder,
                                    .editor = ownPath(),
                                    .editorWords = std::move(editorWords),
                                    .later = [&app](std::function<void()> work) { app->later(std::move(work)); },
                                    .screenOf = [&screens](const Rect& area) { return sourceAt(area, screens); },
                                    .apart = setup.places.apart,
                                    .isTest = setup.places.isTest},
        recorderEvents([&app]() -> App& { return *app; }));
    recordings->findLeftBehind();
    // One that hung may still be saving its recording.
    const AfterHandOver later([&app, &recordings] { app->later([&recordings] { recordings->findLeftBehind(); }); }, setup.places.apart);
    HandOver handOver({.takeAway = SnipView::takeAway,
                       .onAppsThread = [&app](std::function<void()> work) { app->later(std::move(work)); },
                       .letGo =
                           [&app, &shortcuts, &only] {
                               app->finish();
                               app->letGo();
                               shortcuts.letGo();
                               only.letGo();
                           },
                       .startNext = [&setup] { (void)setup.startSelf(QuietWord); },
                       .rescue = [&recordings](std::chrono::milliseconds longest) { (void)recordings->rescue(longest); },
                       .end = [] { TerminateProcess(GetCurrentProcess(), 1); }},
                      setup.places.apart);
    session = std::make_unique<Session>(
        Session::Events{.away =
                            [&app, &snips](bool away) {
                                if (snips) {
                                    snips->setAway(away);
                                }
                                app->setAway(away);
                            },
                        .ending =
                            [&app, &recordings] {
                                // Windows gives five seconds for all of it, and app->finish() takes up to two.
                                constexpr std::chrono::milliseconds ForRecordings{2000};
                                (void)recordings->finishWithin(ForRecordings);
                                app->doWaiting();
                                app->finish();
                            },
                        .closing =
                            [&app, &recordings] {
                                cancelDialogs();
                                recordings->finishAll([&app] { app->close(); });
                            },
                        .screenOff = [&app](bool isOff) { app->setScreenOff(isOff); }},
        setup.places.apart);
    const Stage* const stage = setup.stage.get();
    if (!setup.places.isTest || stage) {
        const auto record = [&, stage](const Rect& area) {
            app::record(area, stage ? stage->source() : sourceAt(area, screens), *app, *recordings);
        };
        snips = std::make_unique<SnipSide>(
            *app, stage ? stage->findSights : [&screens] { return view::sightsOf(screens.look()); },
            SnipSide::Doors{.record = record, .openSettings = [&settings] { settings.open(); }, .hangs = [&handOver] { handOver.begin(); }},
            setup.places.isTest);
    }
    if (stage) {
        stage->ready({.app = *app, .snips = *snips, .recordings = *recordings, .board = *board, .pressGifKeys = pressGifKeys});
    }
    if (!order.folder.empty()) {
        app->chooseFolder(folderAt(order.folder));
    }
    if (order.isNew) {
        SignIn(setup.signIn).set(true);
        app->startHintsOver();
    }
    // Right after setup a card says how to take a snip. Whoever starts the app by hand wants its settings.
    if (!order.isQuiet && !(order.isNew && app->welcome())) {
        settings.open();
    }
    app->run();
    snips.reset();
    return 0;
}

// A picture or a GIF of the person's. One that doesn't move is a picture too.
std::optional<draw::NewSnip::Wanted> chooseFile(const Setup& setup, HWND owner) {
    if (setup.places.isTest) {
        return std::nullopt;  // nobody is there who could choose
    }
    const auto file = pickPicture(owner, setup.places.usualFolder.path);
    if (!file) {
        return std::nullopt;
    }
    const bool isMoving = formatOf(*file) == PictureFormat::Gif && recorder::gif::isMoving(*file);
    return draw::NewSnip::Wanted{.what = isMoving ? Message::What::OpenGif : Message::What::OpenPicture,
                                 .file = {.place = *file, .stamp = files::stampOf(*file)}};
}

int runDrawing(const StartOrder::Snip& snip, const Setup& setup) {
    const std::wstring name = drawingName(setup, snip.taken);
    const OnlyOne only(L"SnippingDrawing" + name, [&] { return bringForward(Role::Editor, name, 0); });
    if (!only.isFirst()) {
        return 0;
    }
    const controls::Controls controls;
    const auto bytes = files::readWhole(snip.file);
    auto picture = bytes ? files::fromPng(*bytes) : std::nullopt;
    if (!picture || std::max(picture->width(), picture->height()) > draw::LongestSide) {
        return 0;  // the file has gone meanwhile, or somebody has opened one that can't be drawn on
    }
    Inbox inbox;
    std::unique_ptr<draw::DrawWindow> window;
    const Link link(
        Role::Editor,
        [&](const Message& message, HWND) {
            if (!window) {
                return false;  // still being made. Whoever wants something asks again
            }
            if (message.what == Message::What::ComeForward) {
                return window->bringForward();
            }
            // The app waits for this to return, so what it says is dealt with afterwards.
            const bool isOurs = message.isSnip && message.recording == snip.taken;
            if (isOurs) {
                inbox.add([&window, message] { (void)window->hear(message); });
            }
            return isOurs;
        },
        name);
    const auto app = [&setup] { return Link::find(Role::App, setup.places.apart); };
    const SettingsStore store(setup.places.registry);
    SettingsDoor settings(setup);
    const auto give = [&](StartOrder::Give::To to) {
        return [&setup, &snip, to](HWND owner, const Image& picture) { givePicture(setup, to, owner, picture, stemOf(snip.file)); };
    };
    window = std::make_unique<draw::DrawWindow>(draw::DrawWindow::Setup{
        .picture = std::move(*picture),
        .snip = snip.taken,
        .saved = snip.saved,
        .isChanged = snip.isChanged,
        .mode = store.load().proDrawing ? draw::Mode::Pro : draw::Mode::Easy,
        .registry = setup.places.registry + L"\\Drawing",
        .isUnseen = setup.places.isTest,
        // Into the app's own folder. It moves the file from there and gives it its name.
        .write = [&setup](const Image& drawn) -> draw::DrawLife::Written {
            const std::wstring& folder = setup.places.ownFolder;
            const std::wstring stem = std::wstring(DrawingName) + std::to_wstring(GetCurrentProcessId());
            const files::Written file =
                files::writeInto(folder, stem, std::wstring(DrawingEnding), files::toPng(drawn), files::Moment::now().fileTime, files::writeNew);
            if (file.error != ERROR_SUCCESS) {
                return files::reasonFor(file.error, folder);
            }
            return file.path;
        },
        .remove = [](const std::wstring& file) { DeleteFileW(file.c_str()); },
        .isAppThere = [app] { return app() != nullptr; },
        .send = [app, &link](const Message& message) { return app() && link.send(app(), message); },
        .startApp = [&setup] { (void)setup.startSelf(QuietWord); },
        .choosePlace = [&setup, &snip](HWND owner, const std::wstring& place) -> std::optional<std::wstring> {
            return choosePlace(setup.places, owner, FileKind::Snip, place, stemOf(place.empty() ? snip.file : place), Offers::AllFormats);
        },
        .hasFolder = [&setup] { return hasFolder(setup.places); },
        .keepMode =
            [&store](draw::Mode mode) {
                const Settings before = store.load();
                Settings after = before;
                after.proDrawing = mode == draw::Mode::Pro;
                store.save(after, before);
            },
        .openSettings = [&settings] { settings.open(); },
        .chooseFile = [&setup](HWND owner) { return chooseFile(setup, owner); },
        .choosePicture = [&setup](HWND owner) { return choosePicture(setup.places, owner); },
        .openWith = give(StartOrder::Give::To::OpenWith),
        .print = give(StartOrder::Give::To::Print),
        .share = give(StartOrder::Give::To::Share)});
    window->run();
    controls::Controls::endProcess(0);
}

int runSettings(const Setup& setup) {
    const OnlyOne only(L"SnippingSettings" + setup.places.apart, [&] { return bringForward(Role::Settings, setup.places.apart, 0); });
    if (!only.isFirst()) {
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
                              .listenForKeys = [](SettingsWindow::Doors::Pressed pressed) -> std::shared_ptr<void> {
                                  return std::make_shared<keys::KeyChooser>(std::move(pressed));
                              },
                              .isFree = keys::isFree,
                              .gifPage = {}},
        setup.places.registry, controls::ControlsWindow::Options{.unseen = setup.places.isTest});
    const Link link(
        Role::Settings,
        [&window](const Message& message, HWND) {
            if (!window || message.what != Message::What::ComeForward) {
                return false;
            }
            return window->window().bringForward();
        },
        setup.places.apart);
    window->window().show();
    window->window().run();
    clipboard.reset();  // it makes good on what it has promised
    controls::Controls::endProcess(0);
}

std::wstring imageOf(HANDLE process) {
    wchar_t path[1024]{};
    DWORD size = 1024;
    return process && QueryFullProcessImageNameW(process, 0, path, &size) ? path : L"";
}

// Another process of the same program. Both paths come from the same place, since there can be two
// ways to one file.
bool isThisProgram(DWORD process) {
    const Handle its(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process));
    return _wcsicmp(imageOf(its.get()).c_str(), imageOf(GetCurrentProcess()).c_str()) == 0;
}

// For someone who is asked whether to save a drawing.
constexpr std::chrono::minutes LongestQuestion{2};

}  // namespace

Setup usualSetup() {
    return {.places = {.ownFolder = ownFolder(), .usualFolder = screenshotsFolder()},
            .signIn = L"Software\\Microsoft\\Windows\\CurrentVersion",
            .classes = L"Software\\Classes",
            .startSelf = startSelf};
}

int run(const StartOrder& order, const Setup& setup) {
    switch (order.as) {
        case StartOrder::As::App: return runApp(order, setup);
        case StartOrder::As::Settings: return runSettings(setup);
        case StartOrder::As::Drawing: return runDrawing(order.snip, setup);
        case StartOrder::As::Give: {
            const Ole ole;
            return setup.places.isTest ? 0 : give(order.give);  // a test must not open anything
        }
        case StartOrder::As::End: return endRunning(isThisProgram, LongestQuestion) ? 0 : 1;
        case StartOrder::As::SaveRest: saveTheRest(setup); return 0;
        case StartOrder::As::CleanUp:
            if (const LeftBehind left = leaveNothingBehind(setup, isThisProgram); !left.folder.empty() && !order.isQuiet) {
                MessageBoxW(nullptr, text(left.isUnsaved ? Text::LeftUnsaved : Text::LeftTheirs, {left.folder}).c_str(), std::wstring(text(Text::AppName)).c_str(),
                            MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
            }
            return 0;
        default: return setup.edit ? setup.edit(order, setup) : 0;
    }
}

}  // namespace snip::app
