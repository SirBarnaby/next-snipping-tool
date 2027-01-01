#include "app/SnipSide.h"

#include "app/Menu.h"
#include "app/Shell.h"
#include "core/ViewMenus.h"
#include "recorder/ForbiddenWindows.h"
#include "recorder/PointerTracker.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <utility>

namespace snip::app {

using namespace std::chrono_literals;
using view::SnipScene;
using view::SnipView;

namespace {

// Windows lets a menu fade away, and it must not be in the snip.
constexpr std::chrono::milliseconds MenuFades{300};

// Looks at some places, spread over all of it.
bool hasBlack(const Image& picture) {
    constexpr std::uint32_t Places = 16;
    for (std::uint32_t i = 0; i < Places * Places; ++i) {
        const std::uint32_t x = (2 * (i % Places) + 1) * picture.width() / (2 * Places);
        const std::uint32_t y = (2 * (i / Places) + 1) * picture.height() / (2 * Places);
        const auto pixel = picture.row(y).subspan(std::size_t{x} * Image::BytesPerPixel, 3);
        if (std::ranges::all_of(pixel, [](std::byte part) { return part == std::byte{0}; })) {
            return true;
        }
    }
    return false;
}

}  // namespace

SnipSide::SnipSide(App& app, SnipView::FindSights findSights, Doors doors, bool isTest)
    : app_(app), doors_(std::move(doors)), state_(app.trayState()), isTest_(isTest) {
    view_ = std::make_unique<SnipView>(std::move(findSights), viewDoors(), known(), isTest);
    if (isTest) {
        return;  // the keys belong to the person at the PC
    }
    keys_ = std::make_unique<keys::KeyListener>(
        [this](KeyAction action, std::uint32_t number) {
            // This is Windows waiting for a key, so nothing is done here.
            view_->hear(action, [this, number] {
                if (auto* const listener = listener_.load()) {
                    listener->answer(number);
                }
            });
        },
        [this] {
            // From here on Win+Shift+S is Windows' own, until the next process is ready.
            if (auto* const listener = listener_.load()) {
                listener->setReady(false);
                listener->setOpen(false);
            }
            doors_.hangs();
        });
    listener_ = keys_.get();
    keys_->setShortcut(app_.settings().takeKeys);
    keys_->setOpen(isHearing_);
    keys_->setReady(isReady_);
}

SnipSide::~SnipSide() {
    listener_ = nullptr;
    keys_.reset();
    view_.reset();
}

SnipView::Known SnipSide::known() const {
    return {.settings = app_.settings(), .folder = app_.trayState().chosen, .look = app_.look(), .areaBefore = app_.areaBefore(), .seriesUntil = app_.seriesUntil()};
}

SnipView::Doors SnipSide::viewDoors() {
    return {.ready =
                [this](bool isReady) {
                    isReady_ = isReady;
                    if (auto* const listener = listener_.load()) {
                        listener->setReady(isReady);
                    }
                },
            .open = [this](bool isOpen) { app_.later([this, isOpen] { app_.setSnipping(isOpen); }); },
            .hears = [this](bool isHearing) { setHearing(isHearing); },
            .taken =
                [this](SnipView::Snip snip) {
                    app_.later([this, snip = std::move(snip)] {
                        // Windows is only asked about its windows if there is something black at all.
                        const bool isForbidden = hasBlack(*snip.picture) && recorder::hasForbiddenWindow(snip.where);
                        (void)app_.snipTaken(snip.picture, snip.where, isForbidden, snip.isByTouch);
                    });
                },
            .recordingComes = [this] { app_.later([this] { app_.recordingComes(); }); },
            .record = [this](const Rect& area) { app_.later([this, area] { doors_.record(area); }); },
            .wished = [this](const SnipScene::Wish& wish) { app_.later([this, wish] { doWish(wish); }); },
            .ask = [this](const SnipScene::Wish& wish, HWND owner) { ask(wish, owner); },
            .movePointer =
                [this](Point to) {
                    if (!isTest_) {
                        SetCursorPos(to.x, to.y);
                    }
                },
            .tipSeen = [this](bool wasLong) { app_.later([this, wasLong] { app_.hintShown(Hint::Folder, wasLong); }); },
            .drawPointer =
                [](Image& picture, const capture::Pointer& pointer) {
                    recorder::PointerTracker tracker(picture.whole());
                    if (const auto place = tracker.placeOf(pointer); place.shape) {
                        place.shape->draw(picture, place.left, place.top);
                    }
                }};
}

void SnipSide::setHearing(bool isHearing) {
    isHearing_ = isHearing;
    if (auto* const listener = listener_.load()) {
        listener->setOpen(isHearing);
    }
}

void SnipSide::startSnip() {
    view_->openLater(MenuFades);
}

void SnipSide::startRecording() {
    view_->open(SnipView::Purpose::Recording);
}

void SnipSide::appChanged() {
    {
        const std::scoped_lock lock(mutex_);
        state_ = app_.trayState();
        hasDarkMenus_ = hasDarkMenus(app_.look(), app_.look().darkApps);
    }
    if (keys_) {
        keys_->setShortcut(app_.settings().takeKeys);
    }
    view_->know(known());
}

void SnipSide::setAway(bool away) {
    if (away) {
        view_->close();
    } else if (keys_) {
        keys_->startAgain();  // Windows may have ended it meanwhile, without a word
    }
}

void SnipSide::doWish(const SnipScene::Wish& wish) {
    using Do = SnipScene::Wish::Do;
    switch (wish.what) {
        case Do::ChooseNumber:
            if (!app_.chooseNumber(wish.number)) {
                view_->tell(text(Text::NoFolderWithNumber, {std::to_wstring(wish.number)}));
            }
            return;
        case Do::ExplorerFolder:
            if (const auto path = folderInExplorer()) {
                app_.chooseFolder(folderAt(*path));
            } else {
                view_->tell(std::wstring(text(Text::NoFolderOpen)));
            }
            return;
        case Do::OpenSettings:
            view_->close();
            doors_.openSettings();
            return;
        case Do::KeepPanel: app_.showPanel(wish.number != 0); return;
        case Do::CopyColor: app_.copyText(ui::colorWords(look::rgb(static_cast<std::uint32_t>(wish.number)))); return;
        default: return;
    }
}

// On the view's thread. The app is hardly ever busy for this long, and then the menu does without.
template <typename Answer>
Answer SnipSide::fromApp(std::function<Answer()> find) {
    const auto answer = std::make_shared<std::promise<Answer>>();
    auto found = answer->get_future();
    app_.later([find = std::move(find), answer] { answer->set_value(find()); });
    return found.wait_for(400ms) == std::future_status::ready ? found.get() : Answer{};
}

// On the view's thread, which waits for the menu.
void SnipSide::ask(const SnipScene::Wish& wish, HWND owner) {
    using Do = SnipScene::Wish::Do;
    if (wish.what == Do::ChooseFolder) {
        askForFolder(owner);
        return;
    }
    TrayState state;
    bool isDark = false;
    {
        const std::scoped_lock lock(mutex_);
        state = state_;
        isDark = hasDarkMenus_;
    }
    const auto items = wish.what == Do::FolderMenu
                           ? folderMenu(state, fromApp<bool>([] { return folderInExplorer().has_value(); }))
                       : wish.what == Do::DelayMenu
                           ? delayMenu(wish.number != 0)
                           : toolbarMenu(fromApp<std::vector<RecentLine>>([this] { return app_.recentLines(); }));
    const auto chosen = showMenu(owner, {wish.below.left, wish.below.bottom}, linesOf(items),
                                 {.isDark = isDark, .comesForward = false});
    if (!chosen) {
        return;
    }
    const ViewItem& item = items[*chosen];
    switch (item.what) {
        case ViewItem::Do::ClipboardOnly: app_.later([this] { app_.chooseFolder(std::nullopt); }); return;
        case ViewItem::Do::Folder:
            if (item.number != 0) {
                app_.later([this, number = item.number] { app_.chooseNumber(number); });
            } else if (!item.isChosen) {
                app_.later([this] { app_.chooseOtherFolder(); });
            }
            return;
        case ViewItem::Do::ExplorerFolder: app_.later([this] { doWish({.what = Do::ExplorerFolder}); }); return;
        case ViewItem::Do::ChooseFolder: askForFolder(owner); return;
        case ViewItem::Do::Recent:
            view_->close();
            app_.later([this, snip = static_cast<SnipNumber>(item.number)] { app_.bringBack(snip); });
            return;
        case ViewItem::Do::SnipLater:
            app_.later([this] { app_.snipComesLater(); });  // before it hears that the view is closed
            view_->openLater(std::chrono::seconds(item.number));
            return;
        default: app_.later([this] { doWish({.what = Do::OpenSettings}); }); return;
    }
}

// Over the dimmed screen, so that the snip goes on afterwards. This window needs all keys itself.
void SnipSide::askForFolder(HWND owner) {
    setHearing(false);
    takeForeground(owner);
    if (const auto path = pickFolder(owner)) {
        app_.later([this, folder = folderAt(*path)] { app_.addFolder(folder); });
    }
}

}  // namespace snip::app
