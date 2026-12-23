// The GIF editor with a made-up recording. Nothing reaches the screen.
//
//   EditGif parts                          everything in the window as Narrator finds it
//   EditGif picture <file.png> [dark] [crop] [freeze] [changes] [narrow]
//   EditGif long                           opening, scrolling and playing 3,000 frames
//
// Pictures only work while the display is on.

#include "ControlsPicture.h"
#include "Timing.h"

#include "recorder/RecordingFiles.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/window/EditorWindow.h"
#include "win/Clock.h"

#include <psapi.h>
#include <uiautomation.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <thread>
#include <vector>

using namespace snip::recorder;
using namespace snip::recorder::editor;
using probe::ComPtr;
using probe::require;
using probe::ticks;
using probe::toMs;
using snip::Image;

namespace {

// ---- A recording ----

void fill(Image& image, int left, int top, int width, int height, std::uint32_t color) {
    for (int y = std::max(top, 0); y < std::min(top + height, static_cast<int>(image.height())); ++y) {
        for (int x = std::max(left, 0); x < std::min(left + width, static_cast<int>(image.width())); ++x) {
            std::memcpy(&image.row(static_cast<std::uint32_t>(y))[static_cast<std::size_t>(x) * 4], &color, 4);
        }
    }
}

// A window with lines of text, one more every few frames, and a bar that fills up.
class Scene {
public:
    Scene(std::uint32_t width, std::uint32_t height) : picture_(width, height) {
        fill(picture_, 0, 0, w(), h(), 0xFF2D6A9F);
        fill(picture_, w() / 10, h() / 10, w() * 8 / 10, h() * 8 / 10, 0xFFFFFFFF);
        fill(picture_, w() / 10, h() / 10, w() * 8 / 10, 32, 0xFFE6E6E6);
    }

    const Image& frame(int number) {
        const int lines = (h() * 8 / 10 - 100) / 20;
        const int line = number / 4 % lines;
        if (number % 4 == 0) {
            fill(picture_, w() / 10 + 16, h() / 10 + 48 + line * 20, w() * 7 / 10, 14, 0xFFFFFFFF);
        }
        for (int word = number % 4 * 3; word < number % 4 * 3 + 3; ++word) {
            const int length = 24 + (number * 7 + word * 13) % 40;
            fill(picture_, w() / 10 + 16 + word * w() / 20, h() / 10 + 50 + line * 20, std::min(length, w() / 20 - 6), 9, 0xFF404040);
        }
        fill(picture_, w() / 10 + 16, h() * 9 / 10 - 24, w() * 7 / 10, 8, 0xFFE6E6E6);
        fill(picture_, w() / 10 + 16, h() * 9 / 10 - 24, w() * 7 / 10 * (number % 100) / 100, 8, 0xFF0078D7);
        return picture_;
    }

private:
    [[nodiscard]] int w() const { return static_cast<int>(picture_.width()); }
    [[nodiscard]] int h() const { return static_cast<int>(picture_.height()); }
    Image picture_;
};

Clip record(std::uint32_t width, std::uint32_t height, int frames, std::unique_ptr<BlockSource> blocks) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height, std::move(blocks));
    Scene scene(width, height);
    std::vector<std::byte> arrow(16 * 16 * 4, std::byte{0xFF});
    const auto pointer = std::make_shared<const PointerShape>(PointerShape::fromColor(16, 16, arrow, 64));
    for (int i = 0; i < frames; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(scene.frame(i))),
                               .pointer = {.shape = pointer, .left = 40 + i % 200, .top = 60 + i % 90},
                               .delay = Hundredths{i % 7 == 0 ? 20 : 5}});
    }
    clip.view.crop = clip.store->area();
    return clip;
}

struct Folder {
    Folder() { std::filesystem::create_directory(path); }
    ~Folder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / (L"EditGif " + std::to_wstring(GetCurrentProcessId()));
};

struct NoApp final : SaveDesk::App {
    bool isThere() override { return false; }
    bool send(const snip::link::Message&) override { return false; }
    void start() override {}
};

double megabytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
}

struct Editor {
    explicit Editor(const Clip& clip)
        : window({.recording = {.clip = clip, .gifBytes = 1'468'006, .number = 1, .saved = {}},
                  .newFile = [this] { return std::make_shared<EditedGif>(folder.path); },
                  .unseen = true},
                 app) {
        window.window().show();
    }
    void wait(const std::function<bool()>& holds, double mostMs = 10000) {
        const auto start = ticks();
        while (!holds() && toMs(ticks() - start) < mostMs) {
            (void)window.step(5);
        }
    }
    void wait(double ms) {
        wait([] { return false; }, ms);
    }

    Folder folder;
    NoApp app;
    EditorWindow window;
};

// ---- Everything in the window ----

std::wstring wordsOf(IUIAutomationElement& element, HRESULT (IUIAutomationElement::*get)(BSTR*)) {
    BSTR words = nullptr;
    (element.*get)(&words);
    const std::wstring result = words ? words : L"";
    SysFreeString(words);
    return result;
}

void print(IUIAutomationTreeWalker& walker, IUIAutomationElement& element, const RECT& window, int depth) {
    RECT place{};
    element.get_CurrentBoundingRectangle(&place);
    BOOL isOn = FALSE;
    BOOL takesFocus = FALSE;
    element.get_CurrentIsEnabled(&isOn);
    element.get_CurrentIsKeyboardFocusable(&takesFocus);
    std::printf("%*s%ls \"%ls\" %ld,%ld %ldx%ld%s%s %ls\n", depth * 2, "",
                wordsOf(element, &IUIAutomationElement::get_CurrentLocalizedControlType).c_str(),
                wordsOf(element, &IUIAutomationElement::get_CurrentName).c_str(), place.left - window.left,
                place.top - window.top, place.right - place.left, place.bottom - place.top, isOn ? "" : " off",
                takesFocus ? " focusable" : "", wordsOf(element, &IUIAutomationElement::get_CurrentAcceleratorKey).c_str());
    ComPtr<IUIAutomationElement> child;
    walker.GetFirstChildElement(&element, &child);
    while (child) {
        print(walker, *child.Get(), window, depth + 1);
        ComPtr<IUIAutomationElement> next;
        walker.GetNextSiblingElement(child.Get(), &next);
        child = next;
    }
}

void printParts(HWND window) {
    require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM");
    {
        ComPtr<IUIAutomation> automation;
        require(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)), "UI Automation");
        ComPtr<IUIAutomationTreeWalker> walker;
        require(automation->get_ControlViewWalker(&walker), "a walker");
        RECT place{};
        GetWindowRect(window, &place);
        // From the window itself it doesn't get there while that is cloaked.
        std::vector<HWND> inside;
        EnumChildWindows(
            window,
            [](HWND child, LPARAM all) {
                reinterpret_cast<std::vector<HWND>*>(all)->push_back(child);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&inside));
        for (const HWND each : inside) {
            wchar_t name[100]{};
            GetClassNameW(each, name, 100);
            std::printf("---- %ls\n", name);
            ComPtr<IUIAutomationElement> root;
            require(automation->ElementFromHandle(each, &root), "the window's element");
            print(*walker.Get(), *root.Get(), place, 0);
        }
    }
    CoUninitialize();
}

void showParts(Editor& editor) {
    editor.wait(600);
    auto done = std::async(std::launch::async, printParts, editor.window.window().window());
    editor.wait([&] { return done.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }, 30000);
    done.get();
}

// ---- A long recording ----

void measureLong() {
    constexpr int Frames = 3000;
    const Folder pictures;
    const auto recording = ticks();
    const Clip clip = record(1920, 1080, Frames, std::make_unique<FileBlocks>(pictures.path));
    std::printf("made %d frames in %.0f ms\n", Frames, toMs(ticks() - recording));

    const double before = megabytes();
    const auto start = ticks();
    const snip::controls::Controls controls;
    Editor editor(clip);
    const double made = toMs(ticks() - start);
    editor.wait([&] { return editor.window.picture().shown() != nullptr; });
    const double first = toMs(ticks() - start);
    editor.wait([&] { return editor.window.strip().picturesShown() >= 10; });
    std::printf("window made after %.0f ms, large picture after %.0f ms, strip in view after %.0f ms\n", made, first,
                toMs(ticks() - start));
    editor.wait(500);
    std::printf("memory of the editor: %.1f MB\n", megabytes() - before);

    // How long the window's thread is busy at a time, which is what makes scrolling stutter.
    const auto busiest = [&](const char* what, int steps, const std::function<void(int)>& act) {
        std::vector<double> times;
        for (int i = 0; i < steps; ++i) {
            const auto began = ticks();
            act(i);
            while (editor.window.step(0) && GetQueueStatus(QS_ALLINPUT) != 0) {
            }
            times.push_back(toMs(ticks() - began));
            editor.wait(8);
        }
        std::ranges::sort(times);
        std::printf("%s: median %.1f ms, longest %.1f ms\n", what, times[times.size() / 2], times.back());
    };
    using winrt::Windows::System::VirtualKey;
    busiest("one frame on", 200, [&](int) { editor.window.press(VirtualKey::Right, false, false); });
    busiest("jump by 97 frames", 30, [&](int i) {
        editor.window.model().select(static_cast<std::size_t>(i * 97));
        editor.window.press(VirtualKey::Right, false, false);
    });
    std::vector<double> filled;
    for (int i = 1; i <= 20; ++i) {
        const auto began = ticks();
        editor.window.model().select(static_cast<std::size_t>(i * 140));
        editor.window.press(VirtualKey::Right, false, false);
        editor.wait([&] { return editor.window.strip().picturesShown() == 0; }, 30);
        editor.wait([&] { return editor.window.strip().picturesShown() >= 10; });
        filled.push_back(toMs(ticks() - began));
    }
    std::ranges::sort(filled);
    std::printf("small pictures after a jump: median %.0f ms, longest %.0f ms\n", filled[filled.size() / 2], filled.back());
    busiest("delete a frame", 30, [&](int) { editor.window.press(VirtualKey::Delete, false, false); });
    busiest("undo", 30, [&](int) { editor.window.press(VirtualKey::Z, true, false); });
    editor.window.press(VirtualKey::A, true, false);
    busiest("show or hide the pointer", 10, [&](int) { editor.window.run(Command::ShowPointer); });
    editor.wait(1000);
    std::printf("memory afterwards: %.1f MB\n", megabytes() - before);
}

void savePicture(Editor& editor, const wchar_t* file, const std::function<bool(const wchar_t*)>& isGiven) {
    if (isGiven(L"dark")) {
        editor.window.window().root().RequestedTheme(xaml::ElementTheme::Dark);
    }
    if (isGiven(L"narrow")) {
        SetWindowPos(editor.window.window().window(), nullptr, 0, 0, 640, 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    editor.window.model().select(5);
    editor.window.model().select(7, true);
    if (isGiven(L"changes")) {
        editor.window.run(Command::ShowChanges);
    }
    if (isGiven(L"crop")) {
        editor.window.run(Command::Crop);
        editor.window.model().setCropFrame({100, 60, 480, 300});
    }
    if (isGiven(L"freeze")) {
        editor.window.run(Command::Freeze);
    }
    editor.window.press(winrt::Windows::System::VirtualKey::None, false, false);
    editor.window.window().root().UpdateLayout();
    editor.wait(1200);
    probe::saveControls(const_cast<snip::controls::ControlsWindow&>(editor.window.window()), file);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto isGiven = [&](const wchar_t* word) {
        return std::any_of(argv + 1, argv + argc, [&](const wchar_t* given) { return std::wcscmp(given, word) == 0; });
    };
    try {
        if (isGiven(L"long")) {
            measureLong();
            return 0;
        }
        const snip::controls::Controls controls;
        Editor editor(record(640, 360, 24, std::make_unique<HeapBlocks>()));
        if (isGiven(L"parts")) {
            showParts(editor);
        } else if (argc >= 3 && isGiven(L"picture")) {
            savePicture(editor, argv[2], isGiven);
        } else {
            std::fputs("EditGif parts | long | picture <file.png> [dark] [crop] [freeze] [changes] [narrow]\n", stderr);
            return 2;
        }
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
