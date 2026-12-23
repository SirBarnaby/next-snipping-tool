#pragma once

#include "app/Inbox.h"
#include "controls/ControlsWindow.h"
#include "controls/SaveQuestion.h"
#include "recorder/editor/EditorLife.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/FinishedGif.h"
#include "recorder/editor/HandOver.h"
#include "recorder/editor/window/FrameStrip.h"
#include "recorder/editor/window/PictureView.h"
#include "recorder/gif/EncodingThreads.h"

#include <functional>
#include <optional>
#include <vector>

namespace snip::recorder::editor {

// The window in which a GIF is edited. Everything that it knows is in the model, and refresh()
// shows it, so no two parts can say different things.
class EditorWindow final : private EditorLife::Window {
public:
    struct Setup {
        Recording recording;
        FinishedGif::NewFile newFile;
        bool unseen = false;  // for tests, see ControlsWindow
    };

    // Needs controls::Controls on this thread, and the app until it is destroyed.
    EditorWindow(const Setup& setup, SaveDesk::App& app);
    ~EditorWindow() override;

    // Until the person has closed it and the app has the GIF.
    void run();
    [[nodiscard]] bool step(DWORD longestWaitMs) { return window_.step(longestWaitMs); }

    // Something the app says. Only notes it.
    void hear(const link::Message& message);

    // A key, if the control that has the focus has no use for it. Says whether it was used.
    bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    void run(Command command);

    // For tests and measurements.
    [[nodiscard]] const controls::ControlsWindow& window() const noexcept { return window_; }
    [[nodiscard]] EditorModel& model() noexcept { return model_; }
    [[nodiscard]] const PictureView& picture() const noexcept { return picture_; }
    [[nodiscard]] const FrameStrip& strip() const noexcept { return strip_; }
    [[nodiscard]] EditorLife& life() noexcept { return life_; }

private:
    struct Button {
        Command command;
        xaml::Controls::Control control;
        std::wstring key;  // as in the tooltip
    };

    // ---- EditorLife::Window ----
    void askToSave() override;
    void hide() override;
    void show() override;
    void end() override;
    void tellAboutSaving() override;

    void bind();
    void setTip(const xaml::DependencyObject& control, const std::wstring& words) const;
    void bindDelay();
    void bindModes();
    void bindSizes();
    [[nodiscard]] Later later();
    [[nodiscard]] Edit edit();

    void refresh();
    void showButtons();
    void showSizes();
    void showMode();
    void showTimes();
    void showFinished();
    void showProblem();
    void adaptToWidth();

    void play();
    void setPlaying();
    void goOn();
    void hearKey(const xaml::Input::KeyRoutedEventArgs& key);
    bool pressInMode(winrt::Windows::System::VirtualKey key, bool shift);
    void takeDelay();
    void changeDelay(int hundredths);
    [[nodiscard]] bool isTyping() const;

    controls::ControlsWindow window_;
    const bool isUnseen_;
    xaml::Controls::Grid content_;
    app::Inbox inbox_;
    EditorModel model_;
    gif::EncodingThreads threads_;
    FinishedGif gif_;
    EditorLife life_;
    std::optional<ProblemWords> ownProblem_;  // one that has nothing to do with saving

    std::vector<Button> buttons_;
    xaml::DispatcherTimer timer_;  // for goOn()
    winrt::Windows::UI::Xaml::Media::CompositionTarget::Rendering_revoker frames_;  // while it plays
    controls::SaveQuestion question_;
    winrt::hstring delayShown_;

    PictureView picture_;
    FrameStrip strip_;
};

}  // namespace snip::recorder::editor
