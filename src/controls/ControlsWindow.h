#pragma once

#include "controls/TitleStrip.h"
#include "controls/Xaml.h"
#include "ui/Measure.h"
#include "win/WindowsLook.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace snip::controls {

// Makes Windows' own controls work on this thread. One for each process, made first and gone
// last. The program needs Controls.manifest.
class Controls {
public:
    Controls();
    ~Controls();
    Controls(const Controls&) = delete;
    Controls& operator=(const Controls&) = delete;

    // Ends the process at once. Call it instead of returning, once everything of ours is done.
    // Taking the controls down can hang inside Windows if one of them is just being drawn (about 1
    // in 350 times, on build 19045). The process would stay then, without a window, and nobody
    // could open that window again.
    [[noreturn]] static void endProcess(int code) noexcept;

private:
    xaml::Hosting::WindowsXamlManager manager_{nullptr};
};

// A window filled with Windows' own controls. It follows light and dark, scaling and the
// keyboard, which such controls don't do by themselves inside a window of ours.
//
// Run it in a process of its own. Memory that the controls take isn't given back before the
// process ends, and a fault in them can't touch the snips then.
class ControlsWindow {
public:
    // Where a window is while it is neither minimized nor maximized, for the next one to open there.
    struct Place {
        POINT corner{};   // on the desktop
        ui::Size size{};  // at 100% scaling
        bool isMaximized = false;
    };
    struct Options {
        std::wstring title;
        // At 100% scaling
        ui::Size size{1120, 740};
        ui::Size least{500, 500};
        std::optional<Place> place = {};  // instead of that size, and of where Windows would put it
        bool unseen = false;  // for tests: works like any other window but never reaches the screen
    };

    explicit ControlsWindow(const Options& options);
    ~ControlsWindow();
    ControlsWindow(const ControlsWindow&) = delete;
    ControlsWindow& operator=(const ControlsWindow&) = delete;

    void setContent(const xaml::UIElement& content);
    void setTitle(const std::wstring& title) const;
    // The content reaches up to the top edge, below the title and its buttons, which have no ground of their own.
    // They take TitleStrip::Height there.
    void setTitleInContent(bool isInContent);
    // It gets larger at once if it has to.
    void setLeast(ui::Size least);
    // Where the person has left it. Nothing if it is still where it came up.
    [[nodiscard]] const std::optional<Place>& place() const noexcept { return place_; }
    [[nodiscard]] Place placeNow() const;
    // What shows while the mouse rests on a control. Not while unseen, because it has a window of
    // its own.
    void setTip(const xaml::DependencyObject& control, const std::wstring& words) const;

    // Light or dark, with everything that opens over the window. It follows Windows by itself, so
    // this is only for tests and pictures.
    void setTheme(xaml::ElementTheme theme) const;

    // Asked before the window closes. Say no to keep it open, for example to ask a question first.
    void onClosing(std::function<bool()> mayClose) { mayClose_ = std::move(mayClose); }
    // Asked when Windows is about to shut down or to sign out: what would be lost now, as one
    // sentence for the person, or nothing. Windows then waits and shows it, and the window is
    // closed like by hand, so onClosing() can ask its question.
    void onWindowsEnds(std::function<std::wstring()> wouldLose) { wouldLose_ = std::move(wouldLose); }
    // Told when something about Windows' look or the scaling has changed. The controls follow by
    // themselves, but not what a program draws for them.
    void onLookChanged(std::function<void(const WindowsLook&)> changed) { lookChanged_ = std::move(changed); }
    // Told of a key while no control has the keyboard, as after a click where there is nothing to
    // click on. No control hears of these.
    void onKey(std::function<void(const xaml::Input::KeyRoutedEventArgs&)> pressed) { keyPressed_ = std::move(pressed); }
    // Also called whenever this event is set, as when someone else has changed the settings.
    void onEvent(HANDLE event, std::function<void()> happened) {
        event_ = event;
        eventHappened_ = std::move(happened);
    }

    void show();
    // False once it is closed. Its process can take a moment longer, and must not say that it has come.
    bool bringForward() const;
    void hide() const;  // until bringForward()
    // The next window may open right over this one, which is about to end.
    void giveUpPlace(bool gives) const;
    void close() const;  // without asking

    // Until the window is closed.
    void run();
    // Handles what has come in, and waits for something if there is nothing. False once the
    // window is closed.
    bool step(DWORD longestWaitMs);

    [[nodiscard]] HWND window() const noexcept { return window_; }
    [[nodiscard]] const WindowsLook& look() const noexcept { return look_.look(); }
    [[nodiscard]] bool isUnseen() const noexcept { return options_.unseen; }
    // Everything in the window. Dialogs need its XamlRoot.
    [[nodiscard]] const xaml::Controls::Grid& root() const noexcept { return root_; }

private:
    static LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept;
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    void dispatch(MSG& message) const;
    void placeOnScreen();
    void restorePlace(const Place& place);
    void keepOnScreen(ui::Size size) const;
    [[nodiscard]] int unseenEdge() const;
    void notePlace();
    [[nodiscard]] ui::Size unscaled(const RECT& area) const;
    void fitContent() const;
    void lookAgain();
    void applyLook() const;
    void closeOpenMenus() const;

    Options options_;
    std::function<bool()> mayClose_;
    std::function<std::wstring()> wouldLose_;
    std::function<void(const WindowsLook&)> lookChanged_;
    std::function<void(const xaml::Input::KeyRoutedEventArgs&)> keyPressed_;
    HANDLE event_ = nullptr;
    std::function<void()> eventHappened_;
    WindowsLookWatch look_;

    HWND window_ = nullptr;
    HWND island_ = nullptr;
    xaml::Hosting::DesktopWindowXamlSource source_{nullptr};
    xaml::Controls::Grid root_{nullptr};
    std::unique_ptr<TitleStrip> strip_;  // once the content has the title
    std::optional<Place> place_;
    Place beforeZoom_;
    bool opensMaximized_ = false;
    bool isUp_ = false;
};

}  // namespace snip::controls
