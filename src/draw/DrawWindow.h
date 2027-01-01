#pragma once

#include "controls/ControlsWindow.h"
#include "controls/SaveQuestion.h"
#include "core/Image.h"
#include "draw/DrawLife.h"
#include "draw/DrawModel.h"
#include "draw/Face.h"
#include "draw/NewSnip.h"
#include "draw/SheetPainter.h"
#include "text/Text.h"
#include "win/Alarm.h"
#include "win/Inbox.h"
#include "win/Worker.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace snip::draw {

// Of a picture that can be drawn on. The graphics card can't hold a longer one.
inline constexpr std::uint32_t LongestSide = 16'384;

// The window for drawing on a snip: what is on the snip, and what becomes of it. Whatever is drawn becomes a mark, as
// in the GIF editor, and can be changed as long as the window is open. How all of that looks is up to its Face, and
// there is one for each mode.
class DrawWindow final {
public:
    struct Setup {
        Image picture;
        std::uint64_t snip = 0;  // the app's number for it
        link::Message::Saved saved;
        bool isChanged = false;  // the picture shows more than the saved file
        Mode mode = Mode::Easy;
        std::wstring registry;  // remembers the tools
        bool isUnseen = false;
        // Those of DrawLife, without what the window does itself. What is left out below is off in the window.
        std::function<DrawLife::Written(const Image& picture)> write;  // on any thread, but one at a time
        std::function<void(const std::wstring& file)> remove;
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;
        std::function<std::optional<std::wstring>(HWND owner, const std::wstring& place)> choosePlace;
        std::function<bool()> hasFolder = {};
        // The person has chosen the other one, for the next snips too.
        std::function<void(Mode mode)> keepMode = {};
        std::function<void()> openSettings = {};
        // Lets the person choose a file, and says what it is.
        std::function<std::optional<NewSnip::Wanted>(HWND owner)> chooseFile = {};
        // The same for a picture to add, which it reads. Throws if that fails.
        std::function<std::optional<Image>(HWND owner)> choosePicture = {};
        // With the snip as it is now. The window is where Windows' own ones open.
        std::function<void(HWND owner, const Image& picture)> openWith = {};
        std::function<void(HWND owner, const Image& picture)> print = {};
        std::function<void(HWND owner, const Image& picture)> share = {};
    };

    // Needs controls::Controls on this thread.
    explicit DrawWindow(Setup setup);
    ~DrawWindow();
    DrawWindow(const DrawWindow&) = delete;
    DrawWindow& operator=(const DrawWindow&) = delete;

    // Until the person has closed it and the app has the snip.
    void run();
    bool bringForward();
    // On this thread. False if it isn't about this snip.
    bool hear(const link::Message& message);

    void run(Command command);
    // Another snip, after so many seconds. This window is out of the way by then.
    void takeNew(int seconds);
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] Mode mode() const noexcept { return mode_; }

    // For tests.
    void answer(DrawLife::Answer answer);
    [[nodiscard]] Image result() { return painter_.drawn(model_.sheet()); }

    // ---- For its faces ----

    // Every change of the model goes through here: does it, and shows what is so now.
    void change(const std::function<void()>& how);
    // Windows couldn't paint what is there now.
    void sayCouldNotDraw();
    void closeProblem();

    [[nodiscard]] const Setup& setup() const noexcept { return setup_; }
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] Inbox& inbox() noexcept { return inbox_; }
    [[nodiscard]] SheetPainter& painter() noexcept { return painter_; }
    [[nodiscard]] DrawModel& model() noexcept { return model_; }
    [[nodiscard]] const DrawModel& model() const noexcept { return model_; }
    [[nodiscard]] const DrawLife& life() const noexcept { return life_; }
    [[nodiscard]] Face& face() const noexcept { return *faces_[static_cast<std::size_t>(mode_)]; }

private:
    [[nodiscard]] DrawLife::Doors lifeDoors();
    [[nodiscard]] NewSnip::Doors newDoors();
    void end();
    [[nodiscard]] DrawLife::Written write(const Sheet& sheet);
    void writeAside(const Sheet& sheet);
    [[nodiscard]] DrawLife::Written writeFile(const Image& picture);
    [[nodiscard]] std::optional<std::wstring> choosePlace(const std::wstring& place) const;
    void bindWindow();
    void use(Mode mode);
    void changeMode(Mode mode);
    // Has the app do it, with the snip as it is now.
    void giveTo(const std::function<void(HWND owner, const Image& picture)>& door);
    void takeWhatShows();
    void renewCopyNow();  // if that is still to come
    void goOn();
    void openFile();
    void addPicture();
    // Ends here and goes on there, once the person has said what becomes of the changes.
    void goTo(NewSnip::Wanted wanted, std::chrono::seconds wait);
    void goOnWithNew();
    [[nodiscard]] bool isLeaving() const noexcept { return isAsking_ || isEnding_ || new_.isAway(); }
    void show();
    void tellProblem();

    Setup setup_;
    controls::ControlsWindow window_;
    Inbox inbox_;
    SheetPainter painter_;
    DrawModel model_;
    DrawLife life_;
    controls::xaml::DispatcherTimer timer_;  // for goOn()
    NewSnip new_;
    Alarm newAlarm_{[this] { goOnWithNew(); }};
    controls::SaveQuestion question_;
    Mode mode_;
    // Each is made when it is needed first. Both stay, since Windows can still have something to say to the one that
    // has just gone.
    std::array<std::unique_ptr<Face>, 2> faces_;
    Sheet leftAs_;  // when it gave up its place
    std::optional<Text> trouble_;  // that only this window knows of
    bool isAsking_ = false;
    bool isEnding_ = false;
    Alarm copyAlarm_{[this] { life_.renewCopy(); }};
    std::mutex writing_;
    std::unique_ptr<Worker> writer_;  // last, so it ends before the rest goes
};

}  // namespace snip::draw
