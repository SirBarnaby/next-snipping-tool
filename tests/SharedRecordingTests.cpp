// A recording in two and three real processes. Each of them is this program with other arguments:
// one that plays the app, and one that plays the editor.

#include "Check.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "core/Number.h"
#include "recorder/FrameRenderer.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/SharedRecording.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Handle;

namespace {

// How a process of this test ends.
constexpr DWORD Fine = 0;
constexpr DWORD WrongPictures = 10;
constexpr DWORD CouldWrite = 11;
constexpr DWORD GotMore = 12;
constexpr DWORD Refused = 13;
constexpr DWORD Threw = 14;
constexpr DWORD Killed = 99;

constexpr std::uint32_t Width = 200;
constexpr std::uint32_t Height = 150;
constexpr int Frames = 5;

class TestFolder {
public:
    TestFolder()
        : path(std::filesystem::temp_directory_path() / (L"Shared recording " + std::to_wstring(GetCurrentProcessId()))) {
        std::filesystem::create_directory(path);
    }
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    // How many files are left. One that was just closed can take a moment to go.
    [[nodiscard]] std::ptrdiff_t files() const {
        std::ptrdiff_t count = 0;
        for (int i = 0; i < 100; ++i) {
            count = std::distance(std::filesystem::directory_iterator(path), {});
            if (count == 0) {
                break;
            }
            std::this_thread::sleep_for(5ms);
        }
        return count;
    }

    const std::filesystem::path path;
};

snip::Image pictureOf(int frame) {
    Random random(static_cast<std::uint32_t>(frame));
    return paint(Width, Height, [&](auto, auto) { return random.color(); });
}

Recording record(const std::filesystem::path& folder) {
    Recording recording;
    recording.clip.store = std::make_shared<PictureStore>(Width, Height, std::make_unique<FileBlocks>(folder));
    for (int i = 0; i < Frames; ++i) {
        recording.clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(recording.clip.store->add(pictureOf(i))),
             .pointer = {},
             .delay = Hundredths{5}});
    }
    recording.clip.view.crop = {.left = 0, .top = 0, .right = Width, .bottom = Height};
    recording.saved.place = L"C:\\a folder\\a.gif";
    return recording;
}

bool isWhole(const Clip& clip) {
    FrameRenderer renderer(clip);
    for (int i = 0; i < Frames; ++i) {
        if (!sameColors(renderer.render(clip.frames.at(static_cast<std::size_t>(i))), pictureOf(i))) {
            return false;
        }
    }
    return clip.frames.size() == Frames;
}

DWORD endOf(const Handle& process) {
    DWORD code = STILL_ACTIVE;
    if (WaitForSingleObject(process.get(), 30'000) == WAIT_OBJECT_0) {
        GetExitCodeProcess(process.get(), &code);
    } else {
        TerminateProcess(process.get(), Killed);
    }
    if (code != Fine && code != Killed) {
        std::fprintf(stderr, "  a process ended with %lu\n", code);
    }
    return code;
}

void waitForFile(const std::filesystem::path& file) {
    for (int i = 0; i < 3000 && !std::filesystem::exists(file); ++i) {
        std::this_thread::sleep_for(5ms);
    }
}

// ---- The editor ----

// Whether anything lets this process change the pictures of the app.
bool canWrite(HANDLE pictures) {
    DWORD written = 0;
    OVERLAPPED at{};
    const Handle writable(CreateFileMappingW(pictures, nullptr, PAGE_READWRITE, 0, 0, nullptr));
    HANDLE more = nullptr;
    const bool gotMore = DuplicateHandle(GetCurrentProcess(), pictures, GetCurrentProcess(), &more,
                                         GENERIC_READ | GENERIC_WRITE, FALSE, 0) != FALSE;
    const Handle greedy(more);
    return WriteFile(pictures, "x", 1, &written, &at) || writable || (gotMore && WriteFile(more, "x", 1, &written, &at));
}

// Whether this process has a handle to something the app left open. The number alone says
// nothing, because one of its own handles can have the same.
bool hasInherited(const std::wstring& secret) {
    const std::size_t comma = secret.find(L',');
    const auto number = reinterpret_cast<HANDLE>(std::stoull(secret.substr(0, comma)));  // not ours to close
    DWORD flags = 0;
    // Before the real one is opened here, because that can get this very number.
    if (!GetHandleInformation(number, &flags)) {
        return false;
    }
    const Handle real(OpenEventW(SYNCHRONIZE, FALSE, secret.substr(comma + 1).c_str()));
    return real && CompareObjectHandles(number, real.get());
}

Handle handleIn(const std::wstring& argument) { return handleFrom(snip::readNumber(argument).value_or(0)); }

// One of several editors after each other. Each deletes the first frame and paints a stripe of its
// own, offers that, and waits to be ended.
DWORD editAgain(const std::vector<std::wstring>& arguments) {
    const std::filesystem::path folder = arguments[2];
    const int round = std::stoi(arguments[3]);
    Recording recording = openShared(handleIn(arguments[4]).get(), handleIn(arguments[5]).get(), folder);
    if (arguments.size() > 7) {
        openEdited(recording, handleIn(arguments[6]).get(), handleIn(arguments[7]).get());
    }
    const auto frames = static_cast<std::size_t>(Frames - round);
    if (!isWhole(recording.clip) || recording.latest().frames.size() != frames ||
        recording.gifBytes != static_cast<std::uint64_t>(round) || recording.saved.place != L"C:\\a folder\\a.gif") {
        return WrongPictures;
    }
    // The last frame has what every editor before has frozen in it.
    const auto last = FrameRenderer(recording.latest()).render(recording.latest().frames.back());
    for (int y = 0; y < Frames; ++y) {
        const auto row = static_cast<std::uint32_t>(10 + y * 20);
        if (colorAt(last, 100, row) != colorAt(pictureOf(y < round ? y : Frames - 1), 100, row)) {
            return WrongPictures;
        }
    }
    Clip clip = recording.latest();
    if (clip.frames.size() > 1) {
        snip::recorder::Mask mask(Width, Height);
        const double row = 10 + round * 20;
        mask.paint({50, row}, {150, row}, 5);
        clip.freeze({.first = 1, .count = clip.frames.size() - 1}, mask);
        clip.remove({.first = 0});
    }
    const SharedRecording offer = shareEdited(recording.clip, clip, static_cast<std::uint64_t>(round) + 1, {});
    std::ofstream(folder / "offering") << numberOf(offer.pictures.get()) << ' ' << numberOf(offer.list.get());
    std::filesystem::rename(folder / "offering", folder / "offer");
    waitForFile(folder / "never");
    return Threw;
}

DWORD edit(const std::vector<std::wstring>& arguments) {
    const std::wstring& what = arguments[1];
    const std::filesystem::path folder = arguments[2];
    if (hasInherited(arguments[3])) {
        return GotMore;
    }
    Handle pictures = handleIn(arguments[4]);
    Handle list = handleIn(arguments[5]);
    if (canWrite(pictures.get())) {
        return CouldWrite;
    }
    Recording recording = openShared(pictures.get(), list.get(), folder);
    pictures.reset();
    list.reset();
    if (what == L"outlive") {
        std::ofstream(folder / "ready") << "x";
        waitForFile(folder / "app is gone");
    }
    if (what == L"die") {
        TerminateProcess(GetCurrentProcess(), Killed);
    }
    if (!isWhole(recording.clip) || recording.saved.place != L"C:\\a folder\\a.gif") {
        return WrongPictures;
    }
    snip::recorder::Mask mask(Width, Height);
    mask.paint({50, 50}, {150, 100}, 60);
    recording.clip.freeze({.first = 1, .count = 2}, mask);
    const auto frozen = FrameRenderer(recording.clip).render(recording.clip.frames[2]);
    const bool isRight = colorAt(frozen, 100, 75) == colorAt(pictureOf(0), 100, 75) &&
                         colorAt(frozen, 0, 0) == colorAt(pictureOf(2), 0, 0);
    return isRight ? Fine : WrongPictures;
}

// ---- The app ----

// An open handle that can be inherited, as a library may leave one. The editor must not get it.
struct Secret {
    [[nodiscard]] std::wstring asArgument() const {
        return std::to_wstring(reinterpret_cast<std::uintptr_t>(handle.get())) + L"," + name;
    }

    std::wstring name = L"Local\\SharedRecordingTests" + std::to_wstring(GetCurrentProcessId());
    SECURITY_ATTRIBUTES inheritable{.nLength = sizeof inheritable, .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE};
    Handle handle{CreateEventW(&inheritable, TRUE, TRUE, name.c_str())};
};

Handle startEditor(const Recording& recording, const std::filesystem::path& folder, const wchar_t* what,
                   const Secret& secret) {
    return startWith(share(recording), nullptr, thisProgram(), {what, folder.wstring(), secret.asArgument()});
}

// Starts an editor and is gone before that has read a picture.
DWORD recordAndDie(const std::filesystem::path& folder) {
    const Secret secret;
    const Recording recording = record(folder);
    const Handle editor = startEditor(recording, folder, L"outlive", secret);
    std::ofstream(folder / "editor") << GetProcessId(editor.get());
    waitForFile(folder / "ready");
    TerminateProcess(GetCurrentProcess(), Killed);
    return Fine;
}

// ---- Tests ----

// Without the list of handles the editor would get the secret. This shows that it can tell.
void wouldNoticeALeak() {
    const TestFolder folder;
    const Secret secret;
    std::wstring command = commandLine({thisProgram(), L"edit", folder.path.wstring(), secret.asArgument(), L"0", L"0"});
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    CHECK(CreateProcessW(thisProgram().c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                         nullptr, &startup, &started) != FALSE);
    const Handle thread(started.hThread);
    const Handle process(started.hProcess);
    DWORD code = 0;
    CHECK(WaitForSingleObject(process.get(), 20'000) == WAIT_OBJECT_0 && GetExitCodeProcess(process.get(), &code));
    CHECK(code == GotMore);
}

void editsInAnotherProcess() {
    const TestFolder folder;
    const Secret secret;
    {
        const Recording recording = record(folder.path);
        CHECK(endOf(startEditor(recording, folder.path, L"edit", secret)) == Fine);
        CHECK(isWhole(recording.clip));  // the editor changed nothing here
        const auto first = startEditor(recording, folder.path, L"edit", secret);
        const auto second = startEditor(recording, folder.path, L"edit", secret);
        CHECK(endOf(first) == Fine && endOf(second) == Fine);
    }
    CHECK(folder.files() == 0);
}

void survivesTheDeathOfTheEditor() {
    const TestFolder folder;
    const Secret secret;
    {
        const Recording recording = record(folder.path);
        CHECK(endOf(startEditor(recording, folder.path, L"die", secret)) == Killed);
        CHECK(isWhole(recording.clip));
        CHECK(std::distance(std::filesystem::directory_iterator(folder.path), {}) == 1);  // ours
    }
    CHECK(folder.files() == 0);
}

// The app lets go of the recording, because its card is gone, while the editor is still open.
void survivesTheAppLettingGo() {
    const TestFolder folder;
    const Secret secret;
    Handle editor;
    {
        const Recording recording = record(folder.path);
        editor = startEditor(recording, folder.path, L"outlive", secret);
    }
    waitForFile(folder.path / "ready");
    std::ofstream(folder.path / "app is gone") << "x";
    CHECK(endOf(editor) == Fine);
    std::filesystem::remove(folder.path / "ready");
    std::filesystem::remove(folder.path / "app is gone");
    CHECK(folder.files() == 0);
}

void survivesTheDeathOfTheApp() {
    const TestFolder folder;
    std::wstring command = L"SharedRecordingTests app \"" + folder.path.wstring() + L"\"";
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    CHECK(CreateProcessW(thisProgram().c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                         nullptr, &startup, &started) != FALSE);
    const Handle thread(started.hThread);
    const Handle app(started.hProcess);
    waitForFile(folder.path / "ready");
    DWORD id = 0;
    std::ifstream(folder.path / "editor") >> id;
    const Handle editor(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, id));
    CHECK(editor != nullptr);
    CHECK(endOf(app) == Killed);
    std::ofstream(folder.path / "app is gone") << "x";
    CHECK(endOf(editor) == Fine);
    for (const char* const each : {"ready", "editor", "app is gone"}) {
        std::filesystem::remove(folder.path / each);
    }
    CHECK(folder.files() == 0);
}

// What an editor has made outlives it, however it ends, and the next one goes on from there.
void goesOnFromTheEditorBefore() {
    const TestFolder folder;
    {
        const Recording recording = record(folder.path);
        std::optional<SharedRecording> edited;
        for (int round = 0; round < Frames - 1; ++round) {
            const Handle editor = startWith(share(recording), edited ? &*edited : nullptr, thisProgram(),
                                            {L"again", folder.path.wstring(), std::to_wstring(round)});
            snip::link::Message::Edited numbers;
            for (int i = 0; i < 3000 && numbers.list == 0; ++i) {  // it can be there and not be readable yet
                std::ifstream(folder.path / "offer") >> numbers.pictures >> numbers.list;
                std::this_thread::sleep_for(5ms);
            }
            edited = takeFrom(editor.get(), numbers);
            TerminateProcess(editor.get(), Killed);
            CHECK(endOf(editor) == Killed && edited.has_value());
            std::filesystem::remove(folder.path / "offer");
            CHECK(std::distance(std::filesystem::directory_iterator(folder.path), {}) == 2);  // never more files than these
        }
        CHECK(isWhole(recording.clip));
        CHECK(!takeFrom(GetCurrentProcess(), {}));
        CHECK(throws<std::system_error>([&] { (void)takeFrom(GetCurrentProcess(), {.pictures = 0x7FFFFFF0, .list = 4}); }));
    }
    CHECK(folder.files() == 0);
}

void refusesWhatIsNoRecording() {
    const TestFolder folder;
    CHECK(throws<std::system_error>([&] { (void)openShared(nullptr, nullptr, folder.path); }));
    CHECK(!handleFrom(0) && !handleFrom(0x7FFFFFF0) && !handleFrom(~std::uint64_t{0}));
    {
        const Recording recording = record(folder.path);
        const SharedRecording shared = share(recording);
        // The list in the place of the pictures, and the other way around.
        CHECK(throws<std::system_error>([&] { (void)openShared(shared.list.get(), shared.pictures.get(), folder.path); }));
        const Handle empty(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 100, nullptr));
        CHECK(throws<ListError>([&] { (void)openShared(shared.pictures.get(), empty.get(), folder.path); }));
        Recording inMemory = recording;
        inMemory.clip.store = std::make_shared<PictureStore>(Width, Height);
        CHECK(throws<std::invalid_argument>([&] { (void)share(inMemory); }));
    }
    CHECK(folder.files() == 0);
}

}  // namespace

int wmain(int count, wchar_t* given[]) {
    const std::vector<std::wstring> arguments(given, given + count);
    if (count > 1) {
        try {
            return static_cast<int>(arguments[1] == L"app"     ? recordAndDie(arguments[2])
                                    : arguments[1] == L"again" ? editAgain(arguments)
                                                               : edit(arguments));
        } catch (const ListError&) {
            return static_cast<int>(Refused);
        } catch (const std::exception&) {
            return static_cast<int>(Threw);
        }
    }
    wouldNoticeALeak();
    editsInAnotherProcess();
    survivesTheDeathOfTheEditor();
    survivesTheAppLettingGo();
    survivesTheDeathOfTheApp();
    goesOnFromTheEditorBefore();
    refusesWhatIsNoRecording();
    return checkResult();
}
