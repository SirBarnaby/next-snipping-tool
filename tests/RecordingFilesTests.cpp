#include "Check.h"
#include "recorder/RecordingFiles.h"
#include "win/Handle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <vector>

using namespace snip::test;
using snip::recorder::FileBlocks;
using snip::recorder::GifFile;
using snip::recorder::leftBehindIn;
using snip::recorder::unfinishedGifIn;

namespace {

// An empty folder that is gone after the test.
class TestFolder {
public:
    TestFolder()
        : path_(std::filesystem::temp_directory_path() /
                ("RecordingFilesTests" + std::to_string(GetCurrentProcessId()))) {
        std::filesystem::create_directory(path_);
    }
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    [[nodiscard]] bool empty() const { return std::filesystem::is_empty(path_); }

private:
    std::filesystem::path path_;
};

// Windows' reason why it failed, or ERROR_SUCCESS if it didn't.
template <typename Action>
DWORD reasonFor(Action&& action) {
    DWORD reason = ERROR_SUCCESS;
    try {
        action();
    } catch (const std::system_error& error) {
        reason = static_cast<DWORD>(error.code().value());
    }
    return reason;
}

std::string contents(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::span<const std::byte> bytesOf(const std::string& text) { return std::as_bytes(std::span(text)); }

void keepsBlocksApart() {
    const TestFolder folder;
    {
        FileBlocks blocks(folder.path());
        std::vector<std::span<std::byte>> given;
        for (int i = 0; i < 3; ++i) {
            given.push_back(blocks.newBlock());
            CHECK(given.back().size() == FileBlocks::BlockSize);
            std::ranges::fill(given.back(), static_cast<std::byte>(given.size()));
        }
        for (std::size_t i = 0; i < given.size(); ++i) {
            CHECK(std::ranges::all_of(
                given[i], [&](std::byte value) { return value == static_cast<std::byte>(i + 1); }));
        }
        CHECK(!folder.empty());
    }
    CHECK(folder.empty());
}

void saysThatTheFolderIsMissing() {
    const TestFolder folder;
    const std::filesystem::path missing = folder.path() / "missing";
    CHECK(reasonFor([&] { FileBlocks blocks(missing); }) == ERROR_PATH_NOT_FOUND);
    CHECK(reasonFor([&] { GifFile file(missing / "a.gif"); }) == ERROR_PATH_NOT_FOUND);
    CHECK(folder.empty());
}

void writesTheGif() {
    const TestFolder folder;
    const std::filesystem::path path = folder.path() / L"Recording \u00f5.gif";
    {
        GifFile file(path);
        file.append(bytesOf("start"));
        file.append(bytesOf(" and more"));
        CHECK(contents(path) == "start and more");  // readable while it is being written
        file.replaceStart(bytesOf("START"));
        file.append(bytesOf("."));
        CHECK(file.size() == 15);
        CHECK(reasonFor([&] { GifFile again(path); }) == ERROR_FILE_EXISTS);
    }
    CHECK(reasonFor([&] { GifFile again(path); }) == ERROR_FILE_EXISTS);
    CHECK(contents(path) == "START and more.");
}

void deletesAGifThatIsToGo() {
    const TestFolder folder;
    const std::filesystem::path path = folder.path() / "a.gif";
    {
        GifFile file(path);
        file.append(bytesOf("start"));
        file.goWithTheApp(true);
        file.append(bytesOf(" and more"));  // Undo may still want it
        file.goWithTheApp(false);
        file.append(bytesOf("."));
    }
    CHECK(contents(path) == "start and more.");
    std::filesystem::remove(path);
    {
        GifFile file(path);
        file.append(bytesOf("start"));
        file.goWithTheApp(true);
        file.goWithTheApp(true);
    }
    CHECK(folder.empty());
}

// What the app does when it starts.
void findsWhatWasLeftBehind() {
    const TestFolder folder;
    CHECK(leftBehindIn(folder.path() / "missing").empty());
    const auto put = [&](const char* name) {
        std::ofstream(folder.path() / name) << "x";
        return folder.path() / name;
    };
    const auto gif = put("{11111111-1111-1111-1111-111111111111}.unfinished.gif");
    const auto pictures = put("{22222222-2222-2222-2222-222222222222}");  // as after a power cut
    const auto others = {put("Recording 2026-12-22 211529.gif"), put("notes.txt"), put("{mine}.txt")};
    {
        FileBlocks running(folder.path());
        (void)running.newBlock();
        GifFile beingWritten(unfinishedGifIn(folder.path()));
        const auto before = std::distance(std::filesystem::directory_iterator(folder.path()), {});
        CHECK(leftBehindIn(folder.path()) == std::vector{gif});
        CHECK(std::distance(std::filesystem::directory_iterator(folder.path()), {}) == before - 1);
    }
    CHECK(!std::filesystem::exists(pictures) && std::filesystem::exists(gif));
    for (const auto& other : others) {
        CHECK(std::filesystem::exists(other));
    }
}

constexpr UINT Crashed = 99;

// Ends without closing anything, as a crash would.
void recordAndCrash(const std::filesystem::path& folder) {
    GifFile canceled(folder / "canceled.gif");
    canceled.append(bytesOf("private"));
    canceled.goWithTheApp(true);
    FileBlocks blocks(folder);
    std::ranges::fill(blocks.newBlock(), std::byte{1});
    GifFile file(folder / "crash.gif");
    file.append(bytesOf("start"));
    file.append(bytesOf(" and a frame"));
    TerminateProcess(GetCurrentProcess(), Crashed);
}

// Runs this program once more, to crash in that folder. Returns how it ended.
DWORD crashElsewhere(const std::filesystem::path& folder) {
    std::array<wchar_t, 1024> program{};
    GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size()));
    std::wstring command = L"RecordingFilesTests \"" + folder.wstring() + L"\"";
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(program.data(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &started)) {
        snip::throwLastError("CreateProcess");
    }
    const snip::Handle thread(started.hThread);
    const snip::Handle process(started.hProcess);
    WaitForSingleObject(process.get(), INFINITE);
    DWORD result = 0;
    GetExitCodeProcess(process.get(), &result);
    return result;
}

void leavesOnlyTheGifAfterACrash() {
    const TestFolder folder;
    CHECK(crashElsewhere(folder.path()) == Crashed);
    const std::filesystem::directory_iterator files(folder.path());
    CHECK(std::distance(begin(files), end(files)) == 1);
    CHECK(contents(folder.path() / "crash.gif") == "start and a frame");
}

}  // namespace

int wmain(int count, wchar_t* arguments[]) {
    if (count == 2) {
        recordAndCrash(arguments[1]);
        return 1;
    }
    keepsBlocksApart();
    saysThatTheFolderIsMissing();
    writesTheGif();
    deletesAGifThatIsToGo();
    findsWhatWasLeftBehind();
    leavesOnlyTheGifAfterACrash();
    return checkResult();
}
