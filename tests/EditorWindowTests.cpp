// The editor's real window with Windows' own controls. It never reaches the screen, and no key or
// mouse is used: what a person does comes through the same functions, or as Narrator does it.

#include "Check.h"
#include "EditorSamples.h"
#include "recorder/editor/window/EditorWindow.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Image;

namespace {

// Frame i has the color i + 1.
Clip recordedFrames(std::uint32_t count, std::uint32_t width = 320, std::uint32_t height = 180) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height);
    for (std::uint32_t i = 0; i < count; ++i) {
        clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(width, height, i + 1))),
             .pointer = {},
             .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = width, .bottom = height};
    return clip;
}

struct Editor {
    explicit Editor(const Clip& clip)
        : window({.recording = {.clip = clip, .gifBytes = 1'468'006, .number = 42, .saved = {.place = L"D:\\Recording 1.gif", .stamp = 1}},
                  .newFile = [this] { return std::make_shared<Files::File>(files, ++files->made); },
                  .unseen = true},
                 app) {
        window.window().show();
    }

    // Handles messages until something holds. False if it doesn't in time.
    bool until(const std::function<bool()>& holds) {
        const auto end = std::chrono::steady_clock::now() + 10s;
        while (!holds()) {
            if (std::chrono::steady_clock::now() > end || !window.step(10)) {
                return holds();
            }
        }
        return true;
    }

    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    FakeApp app;
    EditorWindow window;
};

void showsTheRecording() {
    const auto start = std::chrono::steady_clock::now();
    Editor editor(recordedFrames(8));
    CHECK(editor.until([&] { return editor.window.picture().shown() != nullptr; }));
    std::printf("first picture after %lld ms\n",
                static_cast<long long>((std::chrono::steady_clock::now() - start) / 1ms));
    CHECK(colorAt(*editor.window.picture().shown(), 0) == 1);
    CHECK(editor.until([&] { return editor.window.strip().picturesShown() == 8; }));
}

}  // namespace

int main() {
    try {
        const snip::controls::Controls controls;
        showsTheRecording();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
    return checkResult();
}
