#pragma once

#include "app/App.h"
#include "keys/KeyListener.h"
#include "view/SnipView.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace snip::app {

// The snip view with its shortcut, and the app. The view has a thread of its own and so has the
// listener for the keys, so everything between them and the app goes through here.
class SnipSide {
public:
    struct Doors {
        std::function<void(const Rect& area)> record;  // on the app's thread
        std::function<void()> openSettings;
        std::function<void()> hangs;  // the view does. On a thread that may not wait
    };
    // For the app's thread. The app has to be there for as long as this is. `isTest` keeps it off the
    // screen, and it hears no keys then.
    SnipSide(App& app, view::SnipView::FindSights findSights, Doors doors, bool isTest = false);
    ~SnipSide();
    SnipSide(const SnipSide&) = delete;
    SnipSide& operator=(const SnipSide&) = delete;

    // From the notification area, whose menu has to be gone from the screen first.
    void startSnip();
    void startRecording();
    // Something that the view shows may be different now.
    void appChanged();
    void setAway(bool away);

    // For tests, which play the keys and the mouse.
    [[nodiscard]] view::SnipView& view() noexcept { return *view_; }

private:
    [[nodiscard]] view::SnipView::Doors viewDoors();
    [[nodiscard]] view::SnipView::Known known() const;
    void ask(const view::SnipScene::Wish& wish, HWND owner);
    void askForFolder(HWND owner);
    void setHearing(bool isHearing);  // whether the keys are for the view
    template <typename Answer>
    [[nodiscard]] Answer fromApp(std::function<Answer()> find);
    void doWish(const view::SnipScene::Wish& wish);

    App& app_;
    Doors doors_;
    std::mutex mutex_;  // for the state, which the view's thread makes its menus from
    TrayState state_;
    bool hasDarkMenus_ = false;
    std::atomic<bool> isReady_ = false;
    std::atomic<bool> isHearing_ = false;
    std::atomic<keys::KeyListener*> listener_ = nullptr;
    std::unique_ptr<view::SnipView> view_;
    std::unique_ptr<keys::KeyListener> keys_;  // goes first, because it talks to the view. Null in a test
    bool isTest_;
};

}  // namespace snip::app
