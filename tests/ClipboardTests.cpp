// Runs with a clipboard of its own, see OwnClipboard.h. Files go into a folder of its own under
// the user's temporary files, which is removed again.

#include "Check.h"
#include "OwnClipboard.h"
#include "clipboard/Clipboard.h"
#include "win/Handle.h"

#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <vector>

using namespace snip;
using namespace std::chrono_literals;
using clipboard::Clipboard;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

std::shared_ptr<const Image> picture(std::uint8_t shade, std::uint32_t width = 40, std::uint32_t height = 30) {
    Image image(width, height);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
    std::fill_n(pixels, std::size_t{width} * height, 0xFF000000u | shade * 0x010101u);
    pixels[0] = 0xFF0000FFu;  // blue in the upper left corner
    return std::make_shared<const Image>(std::move(image));
}

// What someone who pastes gets.
struct Pasted {
    std::vector<UINT> formats;
    std::uint32_t corner = 0;
    std::uint32_t middle = 0;
    LONG width = 0;
    LONG height = 0;
    std::wstring file;
    std::string png;
    std::wstring words;
    DWORD effect = 0;
};

UINT named(const wchar_t* name) {
    return RegisterClipboardFormatW(name);
}

Pasted paste(bool alsoFile = true) {
    Pasted result;
    for (int tries = 0; !OpenClipboard(nullptr); ++tries) {
        if (tries > 400) {
            return result;
        }
        Sleep(5);
    }
    for (UINT format = EnumClipboardFormats(0); format != 0; format = EnumClipboardFormats(format)) {
        result.formats.push_back(format);
    }
    if (HANDLE data = GetClipboardData(CF_DIB)) {
        const auto* const header = static_cast<const BITMAPINFOHEADER*>(GlobalLock(data));
        const auto* const pixels = reinterpret_cast<const std::uint32_t*>(header + 1);
        result.width = header->biWidth;
        result.height = header->biHeight;
        CHECK(header->biBitCount == 32 && header->biCompression == BI_RGB && header->biHeight > 0);
        result.corner = pixels[static_cast<std::size_t>(header->biWidth) * (header->biHeight - 1)];
        result.middle = pixels[static_cast<std::size_t>(header->biWidth) * (header->biHeight / 2) + header->biWidth / 2];
        GlobalUnlock(data);
    }
    if (alsoFile) {
        if (HANDLE data = GetClipboardData(CF_HDROP)) {
            wchar_t path[MAX_PATH]{};
            CHECK(DragQueryFileW(static_cast<HDROP>(data), 0xFFFFFFFF, nullptr, 0) == 1);
            DragQueryFileW(static_cast<HDROP>(data), 0, path, MAX_PATH);
            result.file = path;
        }
    }
    if (HANDLE data = GetClipboardData(named(L"PNG"))) {
        result.png.assign(static_cast<const char*>(GlobalLock(data)), GlobalSize(data));
        GlobalUnlock(data);
    }
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        result.words = static_cast<const wchar_t*>(GlobalLock(data));
        GlobalUnlock(data);
    }
    if (HANDLE data = GetClipboardData(named(CFSTR_PREFERREDDROPEFFECT))) {
        result.effect = *static_cast<const DWORD*>(GlobalLock(data));
        GlobalUnlock(data);
    }
    CloseClipboard();
    return result;
}

class Files {
public:
    Files() : folder_(fs::temp_directory_path() / (L"SnippingTestClip" + std::to_wstring(GetCurrentProcessId()))) {
        fs::create_directories(folder_);
    }
    ~Files() {
        std::error_code ignored;
        fs::remove_all(folder_, ignored);
    }
    Files(const Files&) = delete;
    Files& operator=(const Files&) = delete;
    [[nodiscard]] std::wstring make(const std::wstring& name) const {
        const fs::path path = folder_ / name;
        std::ofstream(path, std::ios::binary) << "bytes of " << path.filename().string();
        return path.wstring();
    }

private:
    fs::path folder_;
};

// The clipboard with a note of what it has told.
struct Tested {
    std::atomic<SnipNumber> latest = 0;
    std::atomic<int> refused = 0;
    std::atomic<Clock::rep> at = 0;
    Clipboard clipboard{[this](SnipNumber snip, bool worked) {
        at = Clock::now().time_since_epoch().count();
        refused += worked ? 0 : 1;
        latest = snip;
    }};

    [[nodiscard]] bool waitFor(SnipNumber snip) const {
        for (int i = 0; i < 600 && latest != snip; ++i) {
            Sleep(5);
        }
        return latest == snip;
    }
    // Until the file is there for real, which nobody is told.
    [[nodiscard]] static bool waitForPng() {
        for (int i = 0; i < 400 && !IsClipboardFormatAvailable(named(L"PNG")); ++i) {
            Sleep(5);
        }
        return IsClipboardFormatAvailable(named(L"PNG")) != FALSE;
    }
};

void pastesAsPictureAndAsFile(const Files& files) {
    Tested tested;
    CHECK(!tested.clipboard.holds() && tested.clipboard.file().empty());
    tested.clipboard.copy(1, picture(0x40));
    CHECK(tested.waitFor(1) && tested.refused == 0);
    const Pasted early = paste(false);  // the file isn't there yet, and nobody asks for it
    CHECK(early.width == 40 && early.height == 30 && early.corner == 0xFF0000FFu && early.middle == 0xFF404040u);
    CHECK(early.formats.size() >= 3 && early.formats[0] == CF_DIB && early.formats[1] == CF_HDROP);
    CHECK(early.png.empty() && early.effect == DROPEFFECT_COPY);

    const std::wstring path = files.make(L"one.png");
    tested.clipboard.fileReady(1, path);
    CHECK(tested.waitForPng());
    const Pasted late = paste();
    CHECK(late.file == path && late.png == "bytes of one.png" && late.middle == early.middle);
    CHECK(tested.clipboard.holds() == 1 && tested.clipboard.file() == path);
}

void waitsForTheFile(const Files& files) {
    Tested tested;
    tested.clipboard.copy(1, picture(1));
    CHECK(tested.waitFor(1));
    // Someone pastes the file while it is still being written.
    std::thread writer([&] {
        Sleep(300);
        tested.clipboard.fileReady(1, files.make(L"slow.png"));
    });
    const auto start = Clock::now();
    const Pasted pasted = paste();
    const auto waited = Clock::now() - start;
    writer.join();
    CHECK(pasted.file.ends_with(L"slow.png"));
    CHECK(waited > 200ms && waited < 1500ms);

    // It could not be written, so there is only the picture. Nobody waits long for that.
    tested.clipboard.copy(2, picture(2));
    CHECK(tested.waitFor(2));
    tested.clipboard.noFile(2);
    const Pasted none = paste();
    CHECK(none.file.empty() && none.middle == 0xFF020202u);
}

void keepsPairsTogether(const Files& files) {
    Tested tested;
    for (SnipNumber snip = 1; snip <= 10; ++snip) {
        tested.clipboard.copy(snip, picture(static_cast<std::uint8_t>(snip)));
        if (snip > 1) {
            // The file of the one before comes late, when the next is on the clipboard already.
            tested.clipboard.fileReady(snip - 1, files.make(std::to_wstring(snip - 1) + L".png"));
        }
        if (snip % 3 == 0) {
            Sleep(20);
        }
    }
    CHECK(tested.waitFor(10));
    tested.clipboard.fileReady(10, files.make(L"10.png"));
    CHECK(tested.waitForPng());
    const Pasted pasted = paste();
    CHECK(pasted.middle == 0xFF0A0A0Au && pasted.file.ends_with(L"\\10.png") && pasted.png == "bytes of 10.png");
}

void leavesOthersAlone(const Files& files) {
    Tested tested;
    tested.clipboard.copy(1, picture(1));
    CHECK(tested.waitFor(1));
    CHECK(OpenClipboard(nullptr) && EmptyClipboard() && CloseClipboard());  // someone else copies
    for (int i = 0; i < 200 && tested.clipboard.holds(); ++i) {
        Sleep(5);
    }
    CHECK(!tested.clipboard.holds());
    tested.clipboard.fileReady(1, files.make(L"late.png"));
    Sleep(100);
    CHECK(paste().formats.empty());

    // Someone keeps it open for a while, and we get it afterwards.
    CHECK(OpenClipboard(nullptr));
    tested.clipboard.copy(2, picture(2));
    Sleep(200);
    CHECK(tested.latest == 1);
    CloseClipboard();
    CHECK(tested.waitFor(2) && tested.refused == 0 && paste(false).middle == 0xFF020202u);

    // Someone never lets go. It is said, and nothing hangs.
    CHECK(OpenClipboard(nullptr));
    tested.clipboard.copy(3, picture(3));
    CHECK(tested.waitFor(3) && tested.refused == 1);
    CloseClipboard();
}

void doesntWaitForEachOther(const Files& files) {
    // One that has the clipboard open asks for the file of the first, just when we want to put
    // the second there.
    Tested tested;
    tested.clipboard.copy(1, picture(1));
    CHECK(tested.waitFor(1));
    CHECK(OpenClipboard(nullptr));
    tested.clipboard.copy(2, picture(2));
    Sleep(50);
    tested.clipboard.fileReady(1, files.make(L"asked.png"));
    const auto start = Clock::now();
    CHECK(GetClipboardData(CF_HDROP) != nullptr);
    CHECK(Clock::now() - start < 500ms);
    CloseClipboard();
    CHECK(tested.waitFor(2) && paste(false).middle == 0xFF020202u);
}

void copiesGifsAndText(const Files& files) {
    Tested tested;
    const std::wstring gif = files.make(L"R&D.gif");
    tested.clipboard.copyFile(5, gif);
    CHECK(tested.waitFor(5));
    const Pasted pasted = paste();
    CHECK(pasted.file == gif && pasted.effect == DROPEFFECT_COPY && pasted.width == 0);
    CHECK(tested.clipboard.holds() == 5 && tested.clipboard.file() == gif);

    tested.clipboard.copyText(L"Version 1");
    for (int i = 0; i < 200 && tested.clipboard.holds(); ++i) {
        Sleep(5);
    }
    CHECK(paste().words == L"Version 1" && !tested.clipboard.holds());
}

void showsWhiteOutsideAFreeform() {
    Image shape(2, 1);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(shape.pixels().data());
    pixels[0] = 0x00123456;  // outside
    pixels[1] = 0x80000000;  // half black, at the edge
    Tested tested;
    tested.clipboard.copy(1, std::make_shared<const Image>(std::move(shape)));
    CHECK(tested.waitFor(1));
    const Pasted pasted = paste(false);
    CHECK(pasted.corner == 0xFFFFFFFFu && pasted.middle == 0xFF7F7F7Fu);
}

void keepsItsPromiseAtTheEnd(const Files& files) {
    const std::wstring path = files.make(L"last.png");
    {
        Tested tested;
        tested.clipboard.copy(1, picture(9));
        CHECK(tested.waitFor(1));
        std::thread writer([&] {
            Sleep(150);
            tested.clipboard.fileReady(1, path);
        });
        writer.detach();
        Sleep(10);
    }  // the program ends while the file is still being written
    const Pasted pasted = paste();
    CHECK(pasted.middle == 0xFF090909u && pasted.file == path);
}

// The child: copies a snip and is ended right after.
int copyAndWait() {
    std::promise<void> done;
    Clipboard clipboard([&](SnipNumber, bool worked) {
        if (worked) {
            done.set_value();
        }
    });
    clipboard.copy(1, picture(0x77));
    done.get_future().wait_for(5s);
    std::puts("copied");
    std::fflush(stdout);
    Sleep(10000);
    return 0;
}

void survivesACrash(const wchar_t* program) {
    CHECK(OpenClipboard(nullptr) && EmptyClipboard() && CloseClipboard());
    // It gets the station and the desktop of the one that starts it.
    std::wstring command = L"\"" + std::wstring(program) + L"\" child";
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION process{};
    CHECK(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process));
    CloseHandle(process.hThread);
    const Handle child(process.hProcess);
    for (int i = 0; i < 1000 && !IsClipboardFormatAvailable(CF_DIB); ++i) {
        Sleep(5);
    }
    TerminateProcess(child.get(), 1);
    WaitForSingleObject(child.get(), 5000);
    const auto begin = Clock::now();
    const Pasted pasted = paste();
    CHECK(pasted.width == 40 && pasted.middle == 0xFF777777u);  // the picture is still there
    CHECK(pasted.file.empty() && Clock::now() - begin < 1s);   // and nobody waits for the file
}

void saysHowQuickItIs() {
    Tested tested;
    SnipNumber snip = 0;
    for (const auto& [width, height] : {std::pair{400u, 400u}, std::pair{1920u, 1080u}}) {
        std::vector<double> times;
        const auto image = picture(3, width, height);
        for (int i = 0; i < 40; ++i) {
            const auto start = Clock::now();
            tested.clipboard.copy(++snip, image);
            CHECK(tested.waitFor(snip));
            times.push_back(std::chrono::duration<double, std::milli>(Clock::duration(tested.at.load()) - start.time_since_epoch()).count());
        }
        std::ranges::sort(times);
        std::printf("%u x %u can be pasted after %.1f ms, slowest of 40: %.1f ms\n", width, height, times[20], times.back());
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (const auto result = test::runApart()) {
        return *result;
    }
    if (argc == 2 && std::wstring(argv[1]) == L"child") {
        return copyAndWait();
    }
    {
        const Files files;
        pastesAsPictureAndAsFile(files);
        waitsForTheFile(files);
        keepsPairsTogether(files);
        leavesOthersAlone(files);
        doesntWaitForEachOther(files);
        copiesGifsAndText(files);
        showsWhiteOutsideAFreeform();
        keepsItsPromiseAtTheEnd(files);
        survivesACrash(argv[0]);
        saysHowQuickItIs();
    }
    std::printf("changes to our own clipboard: %lu\n", GetClipboardSequenceNumber());
    return test::checkResult();
}
