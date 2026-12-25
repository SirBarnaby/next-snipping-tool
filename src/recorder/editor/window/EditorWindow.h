#pragma once

#include "app/Inbox.h"
#include "controls/ControlsWindow.h"
#include "controls/SaveQuestion.h"
#include "recorder/Background.h"
#include "recorder/editor/EditorLife.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/FinishedGif.h"
#include "recorder/editor/HandOver.h"
#include "recorder/editor/window/FrameStrip.h"
#include "recorder/editor/window/PictureView.h"
#include "recorder/editor/window/WantedAgain.h"
#include "recorder/gif/EncodingThreads.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// The window in which a GIF is edited. Everything that it knows is in the model, and refresh()
// shows it, so no two parts can say different things.
class EditorWindow final : private EditorLife::Window {
public:
    struct Setup {
        Recording recording;
        FinishedGif::NewFile newFile;
        std::function<SaveDesk::Offer(const Clip& clip, std::uint64_t gifBytes)> offer = {};  // see SaveDesk
        std::filesystem::path file = {};  // that the recording was read from, see FinishedGif
        bool isPart = false;  // of that file, see SaveDesk
        bool unseen = false;  // for tests, see ControlsWindow
        int textPercent = 0;  // for tests: the text size that the window is laid out for, instead of Windows' own
    };

    // Needs controls::Controls on this thread, and the app until it is destroyed. `window` is one with
    // these options() that shows already, if there is one.
    EditorWindow(const Setup& setup, SaveDesk::App& app, std::unique_ptr<controls::ControlsWindow> window = nullptr);
    ~EditorWindow() override;

    // `place` is where the GIF is, or empty.
    [[nodiscard]] static controls::ControlsWindow::Options options(const std::wstring& place, bool unseen);

    // Until the person has closed it and the app has the GIF.
    void run();
    [[nodiscard]] bool step(DWORD longestWaitMs) { return window_.step(longestWaitMs); }

    // Something the app says. False if it wants the window, and that has been closed.
    [[nodiscard]] bool hear(const link::Message& message);
    // Windows shuts down. The window is gone after this.
    void windowsEnds();

    // A key, if the control that has the focus has no use for it. Says whether it was used.
    bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    // The same for the box with the time, before it gets the key itself.
    bool pressInDelay(winrt::Windows::System::VirtualKey key);
    void run(Command command);
    void close();

    // For tests and measurements.
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] EditorModel& model() noexcept { return model_; }
    [[nodiscard]] const EditorLife& life() const noexcept { return life_; }
    [[nodiscard]] const PictureView& picture() const noexcept { return picture_; }
    [[nodiscard]] FrameStrip& strip() noexcept { return strip_; }
    // Also when the text has become larger or smaller.
    void fitText();

private:
    struct Button {
        Command command;
        xaml::Controls::Control control;
        std::wstring key;  // as in the tooltip
    };

    // ---- EditorLife::Window ----
    void askToSave() override;
    void hide() override;
    void freeze() override;
    void show() override;
    void end() override;
    void tellAboutSaving() override;
    void tellCopied() override;

    void bindCommands();
    void bindKeys();
    void bindDelay();
    void bindModes();
    void bindSizes();
    void bindSpeeds();
    void bindWords();
    void bindWindow();
    [[nodiscard]] Later later();

    // Every change of the model goes through here: does it, and shows what is so now.
    void change(const std::function<void()>& how);
    // What was begun but not finished counts before anything else is done.
    void settle();
    void takeWhatShows();
    void stopPlaying();

    void refresh();
    void showButtons();
    void showSizes();
    void showSpeeds();
    void showMode();
    void showTimes();
    void showFinished();
    void showProblem();
    void showProgress();
    void sayWhereItIs();
    void fitLook();
    void fitTimesRow();
    void fitModeRow();
    void leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst);

    void play();
    void setPlaying();
    void goOn();
    void goOnSoon();
    void hearKey(const xaml::Input::KeyRoutedEventArgs& key);
    bool pressWithCtrl(winrt::Windows::System::VirtualKey key, bool shift);
    bool pressInMode(winrt::Windows::System::VirtualKey key, bool shift);
    void takeDelay();
    void nudgeDelay(int hundredths);
    [[nodiscard]] bool isTyping() const;

    std::unique_ptr<controls::ControlsWindow> ownWindow_;
    controls::ControlsWindow& window_;
    xaml::Controls::Grid content_;
    // The lists of two buttons. They have no name any more once their button is in the "..." list.
    xaml::Controls::MenuFlyout sizes_;
    xaml::Controls::MenuFlyout speeds_;
    app::Inbox inbox_;
    EditorModel model_;
    BackgroundThreads background_;
    gif::EncodingThreads threads_;
    FinishedGif gif_;
    EditorLife life_;
    std::optional<ProblemWords> ownProblem_;  // one that has nothing to do with saving

    std::vector<Button> buttons_;
    xaml::DispatcherTimer timer_;          // for goOn()
    xaml::DispatcherTimer progressTimer_;  // before it shows, and until "Copied" goes
    xaml::Media::CompositionTarget::Rendering_revoker frames_;  // while it plays
    controls::SaveQuestion question_;
    WantedAgain wantedAgain_;
    winrt::hstring delayShown_;
    std::wstring said_;            // what Narrator heard last about where it is
    std::size_t lettersInRow_ = 0;  // of what can get longer beside the times
    winrt::hstring modeWords_;      // that the row of the mode was laid out for
    int textPercent_;               // see Setup
    int barsFitFor_ = 100;          // the text size that the bars with buttons have room for

    PictureView picture_;
    FrameStrip strip_;
    std::optional<Clip> speedsFor_;  // which clip the list of speeds is about
};

}  // namespace snip::recorder::editor
