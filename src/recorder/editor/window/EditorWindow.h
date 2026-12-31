#pragma once

#include "app/Inbox.h"
#include "controls/ControlsWindow.h"
#include "controls/SaveQuestion.h"
#include "marks/MarkPainter.h"
#include "recorder/Background.h"
#include "recorder/editor/EditorLife.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/FinishedGif.h"
#include "recorder/editor/FrameSizes.h"
#include "recorder/editor/HandOver.h"
#include "recorder/editor/window/FrameMenu.h"
#include "recorder/editor/window/FrameStrip.h"
#include "recorder/editor/window/PictureView.h"
#include "recorder/editor/window/SettingBoxes.h"
#include "recorder/editor/window/ToolOptions.h"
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
    // What it can't do by itself. `place` is where the GIF is, or empty.
    struct Doors {
        std::function<bool()> hasFolder = {};  // for everything, see SaveDesk
        // Lets the person choose a file, over this window. Nothing if they thought better of it.
        std::function<std::optional<std::wstring>(HWND owner, const std::wstring& place)> choosePlace;
        // Saves one frame as a picture where they want it, and says where that is.
        std::function<std::optional<std::wstring>(HWND owner, const std::wstring& place, std::size_t frame, const Image& picture)> saveFrame;
        std::function<void(const std::wstring& words)> copyWords;
    };

    struct Setup {
        Recording recording;
        FinishedGif::NewFile newFile;
        std::function<SaveDesk::Offer(const Clip& clip, std::uint64_t gifBytes, const std::vector<std::uint64_t>& frameBytes)> offer = {};  // see SaveDesk
        Doors doors;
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
    void run(Command command);
    void close();

    // For tests and measurements.
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] EditorModel& model() noexcept { return model_; }
    [[nodiscard]] const EditorLife& life() const noexcept { return life_; }
    [[nodiscard]] PictureView& picture() noexcept { return picture_; }
    [[nodiscard]] FrameStrip& strip() noexcept { return strip_; }
    [[nodiscard]] SettingBoxes& boxes() noexcept { return boxes_; }
    [[nodiscard]] ToolOptions& toolOptions() noexcept { return options_; }
    [[nodiscard]] FrameMenu& menu() noexcept { return menu_; }
    // Also when the text has become larger or smaller.
    void fitText();

private:
    struct Button {
        Command command;
        xaml::Controls::Primitives::ButtonBase control;
        xaml::Controls::TextBlock words;  // null if it has none
    };

    // ---- EditorLife::Window ----
    void askToSave() override;
    [[nodiscard]] std::optional<std::wstring> choosePlace(const std::wstring& place) override;
    void hide() override;
    void freeze() override;
    void show() override;
    void end() override;
    void tellAboutSaving() override;
    void tellCopied() override;

    void bindCommands();
    void bindKeys();
    void bindStrip();
    void bindWords();
    void bindWindow();
    [[nodiscard]] PictureView::Doors pictureDoors();
    [[nodiscard]] MarkPaint markPaint();
    [[nodiscard]] marks::MarkPainter& painter();
    [[nodiscard]] Later later();

    // Every change of the model goes through here: does it, and shows what is so now.
    void change(const std::function<void()>& how);
    // What was begun but not finished counts before anything else is done.
    void settle();
    void takeWhatShows();
    void stopPlaying();
    void leave();  // the keys are for the picture again

    void refresh();
    void showButtons();
    void showNote();
    void showTimes();
    void hearFinished();
    void showFinished();
    void showPointed();
    void showProblem();
    void showProgress();
    void showDone(std::wstring_view words);
    void sayWhereItIs();
    void setWords(const wchar_t* name, const std::wstring& words);
    void fitLook();
    void fitRows();
    void keepHeightOfOptions();
    void leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst);

    void play();
    void setPlaying();
    void goOn();
    void goOnSoon();
    void hearKey(const xaml::Input::KeyRoutedEventArgs& key);
    // What it means at the moment: for the frames while the keys are for them, and else for marks if there are any.
    [[nodiscard]] Command meant(Command command) const;
    bool pressForMarks(winrt::Windows::System::VirtualKey key, bool shift);
    bool pressArrow(winrt::Windows::System::VirtualKey key, bool shift);
    bool pressToZoom(winrt::Windows::System::VirtualKey key);
    bool endWhatIsBegun(bool counts);
    void moveOn(bool back);
    void save(Command command);
    void saveFrame();
    void takeColor(Rgb color);
    [[nodiscard]] xaml::DependencyObject focused() const;

    std::unique_ptr<controls::ControlsWindow> ownWindow_;
    controls::ControlsWindow& window_;
    xaml::Controls::Grid content_;
    app::Inbox inbox_;
    Doors doors_;
    std::uint64_t recordedBytes_;
    std::optional<marks::MarkPainter> painter_;  // once there is something to paint
    EditorModel model_;
    BackgroundThreads background_;
    gif::EncodingThreads threads_;
    FinishedGif gif_;
    FrameSizes sizes_;
    EditorLife life_;
    std::optional<ProblemWords> ownProblem_;  // one that has nothing to do with saving

    std::vector<Button> buttons_;
    xaml::DispatcherTimer timer_;          // for goOn()
    xaml::DispatcherTimer progressTimer_;  // before it shows, and until "Copied" goes
    xaml::Media::CompositionTarget::Rendering_revoker frames_;  // while it plays
    controls::SaveQuestion question_;
    WantedAgain wantedAgain_;
    std::wstring said_;            // what Narrator heard last about where it is
    double optionsFitIn_ = 0;        // the width of the window for which their row has kept its height
    std::size_t lettersInRows_ = 0;  // of what can get longer in the rows below the picture
    int textPercent_;               // see Setup

    PictureView picture_;
    FrameStrip strip_;
    SettingBoxes boxes_;
    ToolOptions options_;
    FrameMenu menu_;
};

}  // namespace snip::recorder::editor
