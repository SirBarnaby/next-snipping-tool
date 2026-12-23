// The editor's real window with Windows' own controls. It never reaches the screen, and no key or
// mouse is used. What a person does comes the way Narrator does it, or through the function that
// gets the keys.

#include "Check.h"
#include "EditorSamples.h"
#include "recorder/FrameRenderer.h"
#include "recorder/editor/window/EditorWindow.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <uiautomation.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using Microsoft::WRL::ComPtr;
using snip::Image;
using snip::SaveFailure;
using winrt::Windows::System::VirtualKey;
using What = snip::link::Message::What;

namespace {

// Frame i has the color i + 1. The pointer is in all of them.
Clip recordedFrames(std::uint32_t count, std::uint32_t width = 320, std::uint32_t height = 180) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(width, height);
    const auto pointer = whiteSquare(4);
    for (std::uint32_t i = 0; i < count; ++i) {
        clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(width, height, i + 1))),
             .pointer = {.shape = pointer, .left = 300, .top = 170},
             .delay = Hundredths{4}});
    }
    clip.view.crop = {.left = 0, .top = 0, .right = width, .bottom = height};
    return clip;
}

// ---- Narrator's side, on a thread of its own ----

class Reader {
public:
    explicit Reader(HWND window) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        // Asked from the outer window it doesn't get to the controls while that is cloaked.
        const HWND inside = FindWindowExW(window, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_))));
        CHECK(automation_ && SUCCEEDED(automation_->ElementFromHandle(inside, &root_)));
    }
    ~Reader() {
        root_.Reset();
        automation_.Reset();
        CoUninitialize();
    }
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    // Null if there is none, or it is hidden. Waits for it, because the controls make their parts
    // a little later.
    [[nodiscard]] ComPtr<IUIAutomationElement> find(const std::wstring& name, CONTROLTYPEID type) const {
        ComPtr<IUIAutomationElement> found = findNow(name, type);
        for (int i = 0; i < 100 && !found; ++i) {
            std::this_thread::sleep_for(20ms);
            found = findNow(name, type);
        }
        return found;
    }
    [[nodiscard]] ComPtr<IUIAutomationElement> findNow(const std::wstring& name, CONTROLTYPEID type) const {
        VARIANT words{};
        words.vt = VT_BSTR;
        words.bstrVal = SysAllocString(name.c_str());
        VARIANT kind{};
        kind.vt = VT_I4;
        kind.lVal = type;
        ComPtr<IUIAutomationCondition> isNamed;
        ComPtr<IUIAutomationCondition> isKind;
        ComPtr<IUIAutomationCondition> both;
        automation_->CreatePropertyCondition(UIA_NamePropertyId, words, &isNamed);
        automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &isKind);
        automation_->CreateAndCondition(isNamed.Get(), isKind.Get(), &both);
        ComPtr<IUIAutomationElement> found;
        root_->FindFirst(TreeScope_Descendants, both.Get(), &found);
        SysFreeString(words.bstrVal);
        return found;
    }
    [[nodiscard]] bool has(const std::wstring& name, CONTROLTYPEID type) const { return find(name, type) != nullptr; }
    [[nodiscard]] bool hasNo(const std::wstring& name, CONTROLTYPEID type) const {
        for (int i = 0; i < 100 && findNow(name, type); ++i) {
            std::this_thread::sleep_for(20ms);
        }
        return !findNow(name, type);
    }
    [[nodiscard]] bool isOn(const std::wstring& name) const {
        BOOL on = FALSE;
        const auto button = find(name, UIA_ButtonControlTypeId);
        return button && SUCCEEDED(button->get_CurrentIsEnabled(&on)) && on;
    }

    template <typename Pattern, typename Act>
    bool use(const ComPtr<IUIAutomationElement>& element, PATTERNID id, Act act) const {
        ComPtr<Pattern> pattern;
        return element && SUCCEEDED(element->GetCurrentPatternAs(id, IID_PPV_ARGS(&pattern))) && pattern && SUCCEEDED(act(*pattern.Get()));
    }
    bool press(const std::wstring& name) const {
        return use<IUIAutomationInvokePattern>(find(name, UIA_ButtonControlTypeId), UIA_InvokePatternId,
                                               [](auto& button) { return button.Invoke(); });
    }
    bool toggle(const std::wstring& name) const {
        return use<IUIAutomationTogglePattern>(find(name, UIA_ButtonControlTypeId), UIA_TogglePatternId,
                                               [](auto& button) { return button.Toggle(); });
    }
    bool choose(const std::wstring& frame, bool adds = false) const {
        return use<IUIAutomationSelectionItemPattern>(find(frame, UIA_ListItemControlTypeId), UIA_SelectionItemPatternId,
                                                      [adds](auto& item) { return adds ? item.AddToSelection() : item.Select(); });
    }
    bool write(const std::wstring& box, const std::wstring& words) const {
        return use<IUIAutomationValuePattern>(find(box, UIA_EditControlTypeId), UIA_ValuePatternId, [&](auto& value) {
            const BSTR copy = SysAllocString(words.c_str());
            const HRESULT result = value.SetValue(copy);
            SysFreeString(copy);
            return result;
        });
    }

private:
    ComPtr<IUIAutomation> automation_;
    ComPtr<IUIAutomationElement> root_;
};

struct Editor {
    explicit Editor(const Clip& clip)
        : window({.recording = {.clip = clip,
                                .gifBytes = 1'468'006,
                                .number = 42,
                                .saved = {.place = L"D:\\Work\\Recording 1.gif", .stamp = 1}},
                  .newFile = [this] { return std::make_shared<Files::File>(files, ++files->made); },
                  .unseen = true},
                 app) {
        window.window().show();
        CHECK(until([this] { return window.picture().shown() != nullptr; }));
    }

    // Handles messages until something holds. False if it doesn't in time.
    bool until(const std::function<bool()>& holds, std::chrono::milliseconds longest = 10s) {
        const auto end = std::chrono::steady_clock::now() + longest;
        while (!holds()) {
            if (std::chrono::steady_clock::now() > end || !window.step(10)) {
                return holds();
            }
        }
        return true;
    }
    // Does something as Narrator would, while the window goes on.
    bool asNarrator(const std::function<bool(const Reader&)>& act) {
        auto done = std::async(std::launch::async, [&, handle = window.window().window()] {
            const Reader reader(handle);
            return act(reader);
        });
        // What it does may close the window, and then nothing is left to go on.
        until([&] { return done.wait_for(0s) == std::future_status::ready; }, 20s);
        return done.get();
    }
    bool shows(Rgb color) {
        return until([&] { return colorAt(*window.picture().shown(), 0) == color; });
    }
    void hear(What what, SaveFailure why = {}) {
        window.hear({.what = what, .recording = 42, .why = why, .saved = {.place = L"D:\\Work\\Recording 1.gif", .stamp = 2}});
    }
    EditorModel& model() { return window.model(); }

    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    FakeApp app;
    EditorWindow window;
};

bool isSelected(Editor& editor, const std::vector<FrameRange>& frames) { return editor.model().selection() == frames; }

// ---- Tests ----

void tellsNarratorWhatThereIs() {
    Editor editor(recordedFrames(8));
    CHECK(editor.shows(1));
    CHECK(editor.until([&] { return editor.window.strip().picturesShown() == 8; }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        for (const wchar_t* const name :
             {L"Undo", L"Redo", L"Delete frame", L"Crop", L"Resize", L"Freeze part of the picture", L"Show pointer",
              L"Show changes", L"Copy", L"Save", L"Previous frame", L"Play", L"Next frame", L"Longer", L"Shorter"}) {
            if (!reader.has(name, UIA_ButtonControlTypeId)) {
                std::fprintf(stderr, "no button %ls\n", name);
                CHECK(false);
            }
        }
        CHECK(!reader.isOn(L"Undo") && !reader.isOn(L"Previous frame") && reader.isOn(L"Play"));
        CHECK(reader.hasNo(L"Done", UIA_ButtonControlTypeId) && reader.hasNo(L"Close", UIA_ButtonControlTypeId));
        CHECK(reader.has(L"Frames", UIA_ListControlTypeId) && reader.has(L"Shown for (seconds)", UIA_EditControlTypeId));
        CHECK(reader.has(L"Frame 1 of 8, 0.04 seconds", UIA_ListItemControlTypeId));
        CHECK(reader.has(L"Frame 1 of 8, 0.04 seconds", UIA_ImageControlTypeId));
        CHECK(reader.has(L"Start of GIF", UIA_ThumbControlTypeId) && reader.has(L"End of GIF", UIA_ThumbControlTypeId));
        CHECK(reader.has(L"Finished GIF, 320 by 180 pixels, 0.32 s, 1.4 MB", UIA_GroupControlTypeId));
        return true;
    }));
}

void editsWithNarrator() {
    Editor editor(recordedFrames(8));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.choose(L"Frame 3 of 8, 0.04 seconds"); }));
    CHECK(editor.shows(3) && isSelected(editor, {{.first = 2}}));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.choose(L"Frame 6 of 8, 0.04 seconds", true) && reader.choose(L"Frame 7 of 8, 0.04 seconds", true);
    }));
    CHECK(editor.shows(7) && isSelected(editor, {{.first = 2}, {.first = 5, .count = 2}}));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.press(L"Delete 3 frames"); }));
    CHECK(editor.shows(4) && editor.model().clip().frames.size() == 5 && isSelected(editor, {{.first = 2}}));
    CHECK(editor.until([&] { return editor.window.strip().picturesShown() == 5; }));

    CHECK(editor.asNarrator([](const Reader& reader) {
        CHECK(reader.has(L"Frame 5 of 5, 0.04 seconds", UIA_ListItemControlTypeId));
        return reader.press(L"Undo");
    }));
    CHECK(editor.model().clip().frames.size() == 8);

    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show pointer"); }));
    CHECK(!editor.model().clip().view.showsPointer);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show changes"); }));
    CHECK(editor.model().look(Command::ShowChanges).isChecked && !editor.model().look(Command::ShowPointer).isChecked);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.toggle(L"Show changes"); }));

    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.write(L"Shown for (seconds)", L"0,5") && reader.press(L"Longer") && reader.press(L"Next frame");
    }));
    CHECK(editor.model().clip().frames[2].delay == Hundredths{51} && editor.model().current() == 3);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Frame 3 of 8, 0.51 seconds", UIA_ListItemControlTypeId) &&
               reader.write(L"Shown for (seconds)", L"long") && reader.press(L"Previous frame");
    }));
    CHECK(editor.model().clip().frames[3].delay == Hundredths{4});  // that was no time
}

void knowsTheKeys() {
    Editor editor(recordedFrames(8));
    const auto press = [&](VirtualKey key, bool ctrl = false, bool shift = false) { return editor.window.press(key, ctrl, shift); };
    CHECK(press(VirtualKey::Right) && press(VirtualKey::Right) && press(VirtualKey::Right, false, true));
    CHECK(isSelected(editor, {{.first = 2, .count = 2}}) && editor.model().current() == 3 && editor.shows(4));
    CHECK(press(VirtualKey::Left) && isSelected(editor, {{.first = 2}}));
    CHECK(press(VirtualKey::Delete) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::Z, true) && editor.model().clip().frames.size() == 8);
    CHECK(press(VirtualKey::Y, true) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::Z, true) && press(VirtualKey::Z, true, true) && editor.model().clip().frames.size() == 7);
    CHECK(press(VirtualKey::End) && editor.model().current() == 6 && press(VirtualKey::Right) && editor.model().current() == 6);
    CHECK(press(VirtualKey::Home) && press(VirtualKey::Left) && editor.model().current() == 0);
    CHECK(press(VirtualKey::A, true) && isSelected(editor, {{.first = 0, .count = 7}}));
    CHECK(press(VirtualKey::Space) && editor.model().isPlaying() && press(VirtualKey::Space) && !editor.model().isPlaying());
    CHECK(!press(VirtualKey::Escape) && !press(VirtualKey::Enter) && !press(VirtualKey::F1) && !press(VirtualKey::P, true));
    CHECK(press(VirtualKey::S, true) && editor.until([&] { return editor.app.sent.size() == 1; }));
    CHECK(editor.app.sent[0].what == What::SaveGif);
}

void cropsAndFreezes() {
    Editor editor(recordedFrames(4));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.press(L"Crop"); }));
    CHECK(editor.model().mode() == Mode::Cropping);
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Crop area, 320 by 180 pixels", UIA_ImageControlTypeId) && reader.isOn(L"Done") && reader.hasNo(L"Save", UIA_ButtonControlTypeId);
    }));
    for (int i = 0; i < 20; ++i) {
        CHECK(editor.window.press(VirtualKey::Left, false, true) && editor.window.press(VirtualKey::Up, false, true));
    }
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Down, false, false));
    CHECK(editor.model().cropFrame() == Area(1, 1, 301, 161) && editor.model().current() == 0);
    CHECK(editor.window.press(VirtualKey::Enter, false, false) && editor.model().mode() == Mode::Usual);
    CHECK(editor.until([&] { return editor.window.picture().shown()->width() == 300; }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Finished GIF, 300 by 160 pixels, 0.16 s, 1.4 MB", UIA_GroupControlTypeId);
    }));

    editor.window.press(VirtualKey::Right, false, false);
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.press(L"Freeze part of the picture"); }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Brush size", UIA_SliderControlTypeId) && reader.has(L"Paint over what should stay still.", UIA_TextControlTypeId);
    }));
    editor.model().beginStroke({2, 2});
    editor.model().endStroke(true);
    CHECK(colorAt(FrameRenderer(editor.model().clip()).render(editor.model().clip().frames[1]), 0) == 1);
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().mode() == Mode::Usual);
    CHECK(colorAt(FrameRenderer(editor.model().clip()).render(editor.model().clip().frames[1]), 0) == 2);
}

void trimsWithTheKeyboard() {
    Editor editor(recordedFrames(30));
    editor.window.picture().focus();
    editor.model().select(4);
    editor.window.press(VirtualKey::Right, false, false);  // the strip follows
    auto& strip = const_cast<FrameStrip&>(editor.window.strip());
    CHECK(!strip.moveFocus(false));  // it isn't there yet
    CHECK(editor.asNarrator([](const Reader& reader) {
        const auto item = reader.find(L"Frame 6 of 30, 0.04 seconds", UIA_ListItemControlTypeId);
        return item && SUCCEEDED(item->SetFocus());
    }));
    CHECK(editor.until([&] { return strip.hasFocus(); }));
    CHECK(strip.moveFocus(true));  // to the start
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Right, false, false));
    CHECK(editor.model().kept().first == 2 && editor.model().clip().frames.size() == 30);
    CHECK(editor.window.press(VirtualKey::Left, false, false) && editor.model().kept().first == 1);
    CHECK(editor.window.press(VirtualKey::Escape, false, false) && editor.model().kept().count == 30);
    CHECK(editor.window.press(VirtualKey::Right, false, false) && editor.window.press(VirtualKey::Enter, false, false));
    CHECK(editor.model().clip().frames.size() == 29 && editor.shows(2));
    CHECK(strip.moveFocus(false) && strip.moveFocus(false));  // over a frame to the end
    CHECK(editor.window.press(VirtualKey::Left, false, false) && editor.model().kept().count == 28);
    CHECK(strip.moveFocus(true) && editor.model().clip().frames.size() == 28);  // it counts when the end is left
}

void playsTheClip() {
    Editor editor(recordedFrames(5));
    editor.window.run(Command::Play);
    std::size_t furthest = 0;
    const bool moves = editor.until(
        [&] {
            furthest = std::max(furthest, editor.model().current());
            return furthest == 4 && editor.model().current() == 0;  // and starts again
        },
        5s);
    CHECK(moves);
    editor.window.run(Command::Play);
    const std::size_t stopped = editor.model().current();
    CHECK(isSelected(editor, {{.first = stopped}}) && editor.shows(static_cast<Rgb>(stopped) + 1));
}

void closesAtOnceWithoutChanges() {
    Editor editor(recordedFrames(4));
    const HWND window = editor.window.window().window();
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(!editor.until([] { return false; }, 5s));
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.empty());  // nothing was changed

}

// Closes a window with changes and answers the question.
void closeAndAnswer(Editor& editor, const wchar_t* answer) {
    editor.window.run(Command::Delete);
    PostMessageW(editor.window.window().window(), WM_CLOSE, 0, 0);
    CHECK(editor.until([&] { return editor.window.life().isAsking(); }));
    // Often before it is quite open, which has to do.
    CHECK(editor.asNarrator([&](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(answer);
    }));
    editor.until([&] { return !editor.window.life().isAsking(); });
    CHECK(!editor.window.life().isAsking());
}

void staysOpenAfterCancel() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Cancel");
    editor.until([] { return false; }, 300ms);
    CHECK(IsWindowVisible(editor.window.window().window()) && editor.model().hasUnsavedChanges() && editor.app.sent.empty());
    editor.window.run(Command::Undo);
    CHECK(!editor.model().hasUnsavedChanges());
}

void dropsChangesIfTold() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Don't save");
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.empty());
}

void savesAtTheEnd() {
    Editor editor(recordedFrames(4));
    closeAndAnswer(editor, L"Save");
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.size() == 1 && editor.app.sent[0].what == What::SaveGif);
}

void savesAndSaysWhatWentWrong() {
    Editor editor(recordedFrames(4));
    editor.window.run(Command::Delete);
    editor.window.run(Command::Save);
    CHECK(editor.until([&] { return editor.app.sent.size() == 1; }));
    CHECK(editor.asNarrator([](const Reader& reader) { return reader.has(L"Finishing the GIF", UIA_TextControlTypeId); }));
    editor.hear(What::GifNotSaved, SaveFailure::DiskFull);
    CHECK(editor.until([&] { return editor.window.life().problem().has_value(); }));
    CHECK(editor.asNarrator([](const Reader& reader) {
        return reader.has(L"Couldn't save the changes.\nThe disk is full.", UIA_TextControlTypeId) &&
               reader.hasNo(L"Finishing the GIF", UIA_TextControlTypeId) && reader.press(L"Close");
    }));
    CHECK(editor.until([&] { return !editor.window.life().problem(); }) && editor.model().hasUnsavedChanges());

    // Closed with a full disk: it hides, tells the app, and is there again when asked for.
    editor.window.run(Command::DeleteEveryOther);
    editor.files->full = true;
    const HWND window = editor.window.window().window();
    editor.window.life().save(snip::now());
    editor.window.life().close();
    CHECK(!IsWindowVisible(window));
    CHECK(editor.until([&] { return editor.app.sent.size() == 2; }) && editor.app.sent[1].what == What::GifNotSaved);
    editor.hear(What::ShowEditor);
    CHECK(editor.until([&] { return IsWindowVisible(window) != FALSE; }));
    CHECK(editor.model().hasUnsavedChanges() && editor.window.life().problem()->why == SaveFailure::DiskFull);

    editor.files->full = false;
    editor.window.run(Command::Save);
    editor.window.life().close();
    editor.until([] { return false; }, 5s);
    CHECK(editor.window.window().window() == nullptr && editor.app.sent.size() == 3);
}

const std::map<std::string, void (*)()> Tests{
    {"tellsNarratorWhatThereIs", tellsNarratorWhatThereIs},
    {"editsWithNarrator", editsWithNarrator},
    {"knowsTheKeys", knowsTheKeys},
    {"cropsAndFreezes", cropsAndFreezes},
    {"trimsWithTheKeyboard", trimsWithTheKeyboard},
    {"playsTheClip", playsTheClip},
    {"closesAtOnceWithoutChanges", closesAtOnceWithoutChanges},
    {"staysOpenAfterCancel", staysOpenAfterCancel},
    {"dropsChangesIfTold", dropsChangesIfTold},
    {"savesAtTheEnd", savesAtTheEnd},
    {"savesAndSaysWhatWentWrong", savesAndSaysWhatWentWrong},
};

// Each in a process of its own, as in the app: Windows' controls don't take a second window well
// once the first one was closed.
bool passesApart(const std::string& name) {
    std::array<char, MAX_PATH> program{};
    GetModuleFileNameA(nullptr, program.data(), static_cast<DWORD>(program.size()));
    std::string command = '"' + std::string(program.data()) + "\" " + name;
    STARTUPINFOA startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    if (!CreateProcessA(program.data(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &started)) {
        return false;
    }
    const snip::Handle thread(started.hThread);
    const snip::Handle process(started.hProcess);
    DWORD code = 1;
    if (WaitForSingleObject(process.get(), 45'000) != WAIT_OBJECT_0) {
        TerminateProcess(process.get(), 1);
    }
    return GetExitCodeProcess(process.get(), &code) && code == 0;
}

int run(void (*test)()) {
    try {
        const snip::controls::Controls controls;
        test();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int count, char** arguments) {
    if (count == 2) {
        return run(Tests.at(arguments[1]));
    }
    std::map<std::string, std::future<bool>> results;
    for (const auto& [name, test] : Tests) {
        results[name] = std::async(std::launch::async, passesApart, name);
    }
    for (auto& [name, passes] : results) {
        if (!passes.get()) {
            std::fprintf(stderr, "%s didn't pass\n", name.c_str());
            CHECK(false);
        }
    }
    return checkResult();
}
