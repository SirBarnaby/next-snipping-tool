// Saving from the editor with a real process that plays the app: one that takes what it is given,
// one that refuses, one that never answers and one that dies in the middle. And the other way
// around, the app opening real editors. Nothing is shown.

#include "Check.h"
#include "GifReader.h"
#include "EditorSamples.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/AppLink.h"
#include "win/Clock.h"

#include <array>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Handle;
using snip::SaveFailure;
using snip::link::Link;
using snip::link::Message;
using snip::link::Role;
using snip::recorder::gif::EncodingThreads;
using What = Message::What;
using Task = SaveDesk::Task;

namespace {

constexpr std::uint64_t Number = 42;

std::wstring thisProgram() {
    std::array<wchar_t, 1024> name{};
    GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    return name.data();
}

// Handles messages until something holds. False if it doesn't in time.
template <typename Holds>
bool waitFor(Holds holds, snip::Time longest = 20s) {
    const snip::Time end = snip::now() + longest;
    while (!holds()) {
        if (snip::now() > end) {
            return false;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
    return true;
}

struct TestFolder {
    TestFolder()
        : path(std::filesystem::temp_directory_path() / (L"App link " + std::to_wstring(GetCurrentProcessId()))) {
        std::filesystem::create_directory(path);
    }
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    [[nodiscard]] std::ptrdiff_t files() const { return std::distance(std::filesystem::directory_iterator(path), {}); }

    const std::filesystem::path path;
};

// ---- The other process, as the app ----

int playApp(const std::wstring& mood, const std::filesystem::path& folder, const std::wstring& apart) {
    std::optional<std::pair<Message, HWND>> asked;
    bool ends = false;
    const Link app(
        Role::App,
        [&](const Message& message, HWND from) {
            if (message.recording == 0) {  // from the test
                ends = true;
                return true;
            }
            if (mood == L"refuses") {
                return false;
            }
            asked = {message, from};
            return true;
        },
        apart);
    while (waitFor([&] { return ends || asked.has_value(); }, 40s) && !ends) {
        const auto [message, from] = *std::exchange(asked, std::nullopt);
        if (mood == L"dies") {
            TerminateProcess(GetCurrentProcess(), 1);
        }
        if (mood == L"silent") {
            continue;
        }
        Message answer{.what = message.what == What::SaveGif ? What::GifSaved : What::GifCopied, .recording = Number};
        if (message.what == What::SaveGif) {
            answer.saved = {.place = (folder / "saved.gif").wstring(), .stamp = message.saved.stamp + 1};
            std::error_code failure;
            std::filesystem::rename(message.file, answer.saved.place, failure);
            if (failure) {
                answer = {.what = What::GifNotSaved, .recording = Number, .why = SaveFailure::FileInUse};
            }
        }
        (void)app.send(from, answer);
    }
    return 0;
}

// ---- The editor ----

struct Desk {
    explicit Desk(const std::wstring& mood)
        : link(
              Number,
              [this](const Message& message) {
                  later([this, message] { desk.hear(message, snip::now()); });
                  return true;
              },
              {thisProgram(), L"app", mood, folder.path.wstring(), apart}, apart),
          gif(clip, 777, [this] { return std::make_shared<EditedGif>(folder.path); }, threads, [] {}, 1ms),
          desk({.recording = Number,
                .recorded = clip,
                .saved = {},
                .later = [this](std::function<void()> what) { later(std::move(what)); },
                .tell = [this](const SaveDesk::Outcome& outcome) { told.push_back(outcome); }},
               gif, link) {}
    ~Desk() {
        if (link.isThere()) {
            CHECK(link.send({.what = What::ComeForward, .recording = 0}) || refuses);
            CHECK(waitFor([this] { return !link.isThere(); }, 5s));
        }
    }

    void later(std::function<void()> what) {
        const std::scoped_lock lock(mutex);
        waiting.push_back(std::move(what));
    }
    bool untilTold(std::size_t count, snip::Time longest = 20s) {
        return waitFor(
            [&] {
                std::deque<std::function<void()>> next;
                {
                    const std::scoped_lock lock(mutex);
                    next.swap(waiting);
                }
                for (const auto& each : next) {
                    each();
                }
                (void)desk.goOn(snip::now());
                return told.size() >= count;
            },
            longest);
    }

    TestFolder folder;
    std::wstring apart = L" of test " + std::to_wstring(GetCurrentProcessId());
    bool refuses = false;
    Clip clip = recorded();
    std::mutex mutex;
    std::deque<std::function<void()>> waiting;
    std::vector<SaveDesk::Outcome> told;
    EncodingThreads threads{2};
    AppLink link;
    FinishedGif gif;
    SaveDesk desk;
};

int delayIn(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    return static_cast<int>(readGif(std::as_bytes(std::span(text))).frames.at(0).delay);
}

void savesWithARealApp() {
    Desk desk(L"takes");  // it isn't running yet, so this also starts it
    const std::filesystem::path saved = desk.folder.path / "saved.gif";
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), snip::now());
    CHECK(desk.untilTold(1) && !desk.told[0].failure);
    CHECK(delayIn(saved) == 9);
    desk.desk.ask(Task::Save, withDelay(desk.clip, 10), snip::now());
    desk.desk.ask(Task::Copy, withDelay(desk.clip, 10), snip::now());
    CHECK(desk.untilTold(3) && !desk.told[1].failure && !desk.told[2].failure);
    CHECK(delayIn(saved) == 10);
    CHECK(desk.folder.files() == 1);  // nothing of ours is left

    const Handle user(CreateFileW(saved.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    desk.desk.ask(Task::Save, withDelay(desk.clip, 11), snip::now());
    CHECK(desk.untilTold(4) && desk.told[3].failure && desk.told[3].why == SaveFailure::FileInUse);
}

void keepsTheFileIfTheAppRefuses() {
    Desk desk(L"refuses");
    desk.refuses = true;
    desk.link.start();
    CHECK(waitFor([&] { return desk.link.isThere(); }));
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), snip::now());
    CHECK(desk.untilTold(1) && desk.told[0].failure);
    CHECK(desk.folder.files() == 0);  // the edits are still in the window, so the file isn't needed
    // A new app in a better mood takes it.
    for (HWND app = nullptr; (app = Link::find(Role::App, desk.apart)) != nullptr;) {
        DWORD id = 0;
        GetWindowThreadProcessId(app, &id);
        const Handle process(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, id));
        TerminateProcess(process.get(), 0);
        WaitForSingleObject(process.get(), 5000);
    }
    desk.refuses = false;
}

void noticesAnAppThatDies() {
    Desk desk(L"dies");
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), snip::now());
    CHECK(desk.untilTold(1) && desk.told[0].failure && !desk.told[0].why);
    // The app had taken it, so it stays for its next start.
    const auto left = leftBehindIn(desk.folder.path);
    CHECK(left.size() == 1 && delayIn(left.front()) == 9);
}

void waitsForAnAppThatIsSilent() {
    Desk desk(L"silent");
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9), snip::now());
    CHECK(!desk.untilTold(1, 2s) && desk.desk.isSaving());  // up to a minute, see SaveDeskTests
}

// While the editor still has a finished file, an app that starts must not take it for a leftover.
void guardsWhatIsNotTakenYet() {
    const TestFolder folder;
    {
        EditedGif gif(folder.path);
        gif.append(std::as_bytes(std::span("GIF", 3)));
        CHECK(leftBehindIn(folder.path).empty());
        const std::filesystem::path path = gif.close();
        CHECK(leftBehindIn(folder.path).empty() && std::filesystem::exists(path));
        std::filesystem::rename(path, folder.path / "moved.gif");  // as the app does once it has it
        std::filesystem::rename(folder.path / "moved.gif", path);
    }
    CHECK(folder.files() == 0);
    std::filesystem::path path;
    {
        EditedGif gif(folder.path);
        path = gif.close();
        gif.giveAway();
    }
    CHECK(leftBehindIn(folder.path) == std::vector{path});
}

// Windows ends an editor that is still writing one GIF, and has another one ready to be saved.
int writeAndDie(const std::filesystem::path& folder) {
    EditedGif ready(folder);
    ready.append(std::as_bytes(std::span("GIF", 3)));
    (void)ready.close();
    EditedGif half(folder);
    half.append(std::as_bytes(std::span("GIF", 3)));
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}

void leavesNoHalfGif() {
    const TestFolder folder;
    std::wstring command = commandLine({thisProgram(), L"write", folder.path.wstring()});
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    CHECK(CreateProcessW(thisProgram().c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                         &started) != FALSE);
    const Handle thread(started.hThread);
    const Handle process(started.hProcess);
    DWORD code = 0;
    CHECK(WaitForSingleObject(process.get(), 20'000) == WAIT_OBJECT_0 && GetExitCodeProcess(process.get(), &code));
    CHECK(code == 3 && leftBehindIn(folder.path).size() == 1 && folder.files() == 1);
}

// ---- The app opens editors ----

int playEditor(const std::vector<std::wstring>& arguments) {
    const std::filesystem::path folder = arguments[3];
    Handle pictures = handleFrom(arguments[4]);
    Handle list = handleFrom(arguments[5]);
    const Recording recording = openShared(pictures.get(), list.get(), folder);
    int forward = 0;
    AppLink link(
        recording.number,
        [&](const Message& message) {
            forward += message.what == What::ShowEditor ? 1 : 0;
            return true;
        },
        {thisProgram()}, arguments[2]);
    std::ofstream(folder / ("open " + std::to_string(recording.number))) << "x";
    const bool wasCalled = waitFor([&] { return forward > 0 || std::filesystem::exists(folder / "close"); });
    return wasCalled ? 10 + forward : 1;
}

void opensOneEditorForEachRecording() {
    const TestFolder folder;
    const std::wstring apart = L" of editors " + std::to_wstring(GetCurrentProcessId());
    const Link app(Role::App, [](const Message&, HWND) { return true; }, apart);
    Editors editors(thisProgram(), {L"editor", apart}, folder.path, apart);
    Recording first{.clip = recorded(), .number = 1};
    first.clip.store = std::make_shared<PictureStore>(20, 20, std::make_unique<FileBlocks>(folder.path));
    for (ClipFrame& frame : first.clip.frames) {
        frame.picture = std::make_shared<const StoredPicture>(first.clip.store->add(plain(20, 20, 5)));
    }
    Recording second = first;
    second.number = 2;

    editors.open(first, app);
    editors.open(first, app);  // pressed twice, before the first one is there
    editors.open(second, app);
    CHECK(editors.count() == 2);
    CHECK(waitFor([&] { return std::filesystem::exists(folder.path / "open 1") && std::filesystem::exists(folder.path / "open 2"); }));
    editors.open(first, app);  // comes forward, and in this test ends by that
    CHECK(waitFor([&] { return editors.count() == 1; }));
    std::ofstream(folder.path / "close") << "x";
    CHECK(waitFor([&] { return editors.count() == 0; }));
}

}  // namespace

int wmain(int count, wchar_t* given[]) {
    const std::vector<std::wstring> arguments(given, given + count);
    if (count == 5 && arguments[1] == L"app") {
        return playApp(arguments[2], arguments[3], arguments[4]);
    }
    if (count == 6 && arguments[1] == L"editor") {
        return playEditor(arguments);
    }
    if (count == 3 && arguments[1] == L"write") {
        return writeAndDie(arguments[2]);
    }
    guardsWhatIsNotTakenYet();
    leavesNoHalfGif();
    savesWithARealApp();
    keepsTheFileIfTheAppRefuses();
    noticesAnAppThatDies();
    waitsForAnAppThatIsSilent();
    opensOneEditorForEachRecording();
    return checkResult();
}
