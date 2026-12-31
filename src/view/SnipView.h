#pragma once

#include "core/Image.h"
#include "core/Settings.h"
#include "core/SnipKeys.h"
#include "ui/Canvas.h"
#include "ui/Paint.h"
#include "ui/Painter.h"
#include "view/ScreenLayers.h"
#include "view/Shot.h"
#include "view/SnipScene.h"
#include "win/Clock.h"
#include "win/Inbox.h"
#include "win/WindowsLook.h"
#include "win/Worker.h"

#include <windows.h>

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace snip::view {

// The dimmed screen on which an area is chosen. It has a thread of its own, so nothing that the app
// does can hold it up. Its windows are made at the start and stay there, cloaked, so showing them
// takes no more than a moment.
class SnipView {
public:
    enum class Purpose { Snip, Recording };
    struct Snip {
        std::shared_ptr<const Image> picture;
        Rect where;  // on the desktop
        bool isByTouch = false;  // with a finger or a pen
    };

    // All of these are called on the view's thread. But for `ask` they may only pass it on.
    struct Doors {
        // Whether a snip could start at once. If not, the shortcut belongs to Windows' own tool.
        std::function<void(bool isReady)> ready;
        std::function<void(bool isOpen)> open;
        // Whether the keys are for the view, or for a menu of it.
        std::function<void(bool isHearing)> hears;
        std::function<void(Snip snip)> taken;
        std::function<void()> recordingComes;          // before the view is closed for one
        std::function<void(const Rect& area)> record;  // lies on one screen
        std::function<void(const SnipScene::Wish& wish)> wished;
        // Shows a menu, and comes back once it is closed. It gets its keys from the view, as WM_KEYDOWN to
        // `owner`, because nothing may rely on being in front.
        std::function<void(const SnipScene::Wish& wish, HWND owner)> ask;
        std::function<void(Point to)> movePointer;  // after an arrow key
        std::function<void(bool wasLong)> tipSeen;  // the hint about folders is gone, and was there long enough to be read
        Shot::DrawPointer drawPointer;              // on the thread that reads pictures
    };
    // What the app knows and the view shows.
    struct Known {
        Settings settings;
        std::optional<std::wstring> folder;  // the name of the one in use
        WindowsLook look;
        // The last one of before the app was started. After that the view knows it by itself.
        std::optional<Rect> areaBefore = {};
        // One that is opened before then is one of several snips, and may offer a folder for them.
        std::optional<Time> seriesUntil = {};

        friend bool operator==(const Known&, const Known&) = default;
    };
    using FindSights = std::function<std::vector<Sight>()>;

    // `isUnseen` keeps everything off the screen, for a test.
    SnipView(FindSights findSights, Doors doors, Known known, bool isUnseen = false);
    ~SnipView();
    SnipView(const SnipView&) = delete;
    SnipView& operator=(const SnipView&) = delete;

    // ---- from any thread
    // A key that belongs to it. `done` is called once it has been dealt with.
    void hear(const KeyAction& action, std::function<void()> done = {});
    void open(Purpose purpose);
    // For a menu that has to be open in the snip. If an area for a GIF was being chosen, it is for one
    // again.
    void openLater(std::chrono::milliseconds wait);
    void close();                                    // as when the PC is locked
    void know(Known known);
    // Why a key did nothing, just below the toolbar. It goes with the next key or click, or by itself.
    void tell(std::wstring words);

    // Takes the windows of all views in this process off the screen, on any thread but theirs, which may
    // hang. Windows does that itself (tried with probes/StuckWindow). There is no way back.
    static void takeAway() noexcept;

    // For tests: its windows, in the order of the screens, and what they show.
    [[nodiscard]] const std::vector<HWND>& windows() const noexcept { return handles_; }

private:
    class Pane;
    struct Open {
        SnipScene scene;
        std::shared_ptr<Shot> shot;
        std::vector<bool> isFrozen;     // for each screen, whether its picture shows
        bool isHeld = false;            // all of them do
        std::size_t lineDrawn = 0;      // points of a freeform line that are drawn already
    };
    // One whose area is chosen, but not all of its pictures are there yet.
    struct Pending {
        std::shared_ptr<Shot> shot;
        Rect area;
        std::vector<Point> line;
        bool isByTouch;
        Time until;
    };

    void run(std::promise<void> started) noexcept;
    void loop();
    void setUp();
    void takeDown();

    // What fails here must not get lost, or the view could stay half open. loop() ends then, and
    // everything is made once more.
    template <typename Work>
    void attempt(Work&& work) noexcept {
        try {
            work();
        } catch (...) {
            hasFailed_ = true;
        }
    }
    void add(std::function<void()> work) { inbox_->add([this, work = std::move(work)] { attempt(work); }); }

    void act(const KeyAction& action);
    void actInMenu(const KeyAction& action);
    [[nodiscard]] SnipScene::ColorsAround colorsHere() const;
    void answer();
    [[nodiscard]] SnipScene::Facts factsFor(Purpose purpose);
    void rehearse();
    void prepare();
    void release();
    void start(Purpose purpose);
    // How it goes off the screen, which depends on what was snipped.
    enum class End { Usual, Area, WholeScreen };
    void hide(End end = End::Usual, bool snipComes = false);
    void leave(End end);
    void takeOff();
    void finish();
    void deliver();
    void heardNews();
    void takeKeys();
    [[nodiscard]] std::shared_ptr<Shot> makeShot();

    void mouse(UINT message, Point at);
    bool isByTouch_ = false;  // the last press
    void handleWish(const std::optional<SnipScene::Wish>& wish);
    void goOnAfter();  // whatever has just happened to the scene

    void update();
    void showArea();
    void showToolbar();
    void showPanel();
    void showHelp();
    void offerFolder();
    void showTip();
    void showNote(std::wstring words);
    void dropNote();
    void showLine();
    void showNames();
    void pressed(std::size_t button);
    void sayWhereItIs() const;
    [[nodiscard]] ScreenLayers::Lines linesFor(unsigned dpi) const;
    [[nodiscard]] ui::Colors colors() const { return {.palette = known_.look.apps, .accent = known_.look.accent, .shades = known_.look.shades}; }

    FindSights findSights_;
    Doors doors_;
    Known known_;
    bool isUnseen_;
    std::vector<HWND> handles_;

    // From here on only the view's own thread
    std::optional<Inbox> inbox_;
    std::optional<ui::Fonts> fonts_;
    std::optional<ui::Painter> toolbarPainter_;  // each thing has its own, because they differ in size
    std::optional<ui::Painter> panelPainter_;
    std::optional<Worker> reader_;
    std::vector<Sight> sights_;
    std::vector<std::unique_ptr<Pane>> panes_;
    std::shared_ptr<Shot> next_;  // begun with Win+Shift
    std::vector<SnipWindow> windowsThere_;
    bool isPrepared_ = false;  // the keys for it are held
    std::optional<Open> open_;
    HWND inFrontBefore_ = nullptr;  // the program that gets the front back, if the view had to take it
    std::vector<Pending> pending_;
    bool owesClosed_ = false;  // nobody has heard yet that it is closed, since the snip goes first
    std::optional<TakenArea> last_;
    std::optional<Time> opensAt_;
    Purpose opensFor_ = Purpose::Snip;
    std::optional<Time> looksAgainAt_;  // after a fault of the graphics chip
    std::optional<Time> goneAt_;        // it is closed, and only fades until then
    bool isDirty_ = false;
    bool isInMenu_ = false;
    bool hasFailed_ = false;
    std::function<void()> answer_;  // whoever sent the key waits for it
    bool isEnding_ = false;

    // What is drawn already
    ui::ToolbarLayout toolbar_;
    bool isToolbarIn_ = false;  // or on its way in
    ui::Pointed pointed_;
    std::optional<ui::Colors> toolbarColors_;
    ui::PanelLayout panel_;
    Time panelDrawn_{};
    std::optional<Time> panelDue_;
    std::optional<Time> noteUntil_;
    std::optional<ui::HelpLayout> help_;
    std::optional<Time> tipAt_;     // it is about to be offered
    std::optional<Time> tipSince_;  // it is there
    bool isTipUsed_ = false;        // one of its buttons was pressed
    struct Tip {
        ui::TipLayout layout;
        ui::Pointed pointed;

        friend bool operator==(const Tip&, const Tip&) = default;
    };
    std::optional<Tip> tip_;
    std::optional<std::size_t> saidFocus_;
    std::optional<SnipKind> saidKind_;
    bool saidRecording_ = false;

    std::thread thread_;
};

}  // namespace snip::view
