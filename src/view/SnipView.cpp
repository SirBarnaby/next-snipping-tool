#include "view/SnipView.h"

#include "core/Panel.h"
#include "text/Text.h"
#include "theme/AccentLine.h"
#include "ui/Sample.h"
#include "ui/Tips.h"
#include "ui/WindowAutomation.h"
#include "win/ClickThrough.h"
#include "win/CrossPointer.h"
#include "win/HiddenWindow.h"
#include "win/OutOfPictures.h"
#include "win/PointerOn.h"
#include "win/Rights.h"
#include "win/SnipWindows.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <objbase.h>
#include <windowsx.h>

#include <algorithm>
#include <functional>
#include <stdexcept>
#include <utility>

namespace snip::view {

using namespace std::chrono_literals;
using Do = SnipScene::Wish::Do;

namespace {

constexpr wchar_t WindowClass[] = L"SnippingView";
constexpr UINT PressMessage = WM_APP;  // a button, by Narrator
// The numbers in the panel change this often at most. Nobody reads faster, and its place and all
// lines follow the pointer with every redraw all the same.
constexpr Time BetweenPanels = 8ms;

// The hint waits until the toolbar has come, and comes only if nothing has happened by then.
constexpr Time BeforeTip = 500ms;
// Long enough to read it, or at least to see what it is about
constexpr Time LongForATip = 1500ms;

// A picture that doesn't come by then never will, as when the PC was locked in the middle of it.
constexpr Time LongestWait = 3s;

DWORD msUntil(Time moment) {
    const Time left = moment - now();
    // One more, because Windows wakes up a little too early.
    return left <= 0ns ? 0 : static_cast<DWORD>(std::chrono::duration_cast<std::chrono::milliseconds>(left).count()) + 1;
}

HRESULT cloak(HWND window, bool isCloaked) noexcept {
    const BOOL value = isCloaked;
    return DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof value);
}

Rect boundsOf(std::span<const Point> points, int around) {
    Rect area;
    for (const Point& at : points) {
        area = area.united({at.x - around, at.y - around, at.x + around + 1, at.y + around + 1});
    }
    return area;
}

// The part of a line drawn by hand that lies in `area`, see-through around it.
Image paintLine(std::span<const Point> line, const Rect& area, const ScreenLayers::Lines& how, ui::Fonts& fonts) {
    return ui::drawImage({area.width(), area.height()}, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget& target) {
        canvas.clear({0, 0, 0, 0});
        ComPtr<ID2D1Factory> factory;
        target.GetFactory(&factory);
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        require(factory->CreatePathGeometry(&path), "a line");
        require(path->Open(&sink), "a line");
        const auto in = [&](const Point& at) {
            return D2D1::Point2F(static_cast<float>(at.x - area.left) + 0.5f, static_cast<float>(at.y - area.top) + 0.5f);
        };
        sink->BeginFigure(in(line.front()), D2D1_FIGURE_BEGIN_HOLLOW);
        for (const Point& at : line.subspan(1)) {
            sink->AddLine(in(at));
        }
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        require(sink->Close(), "a line");
        ComPtr<ID2D1StrokeStyle> round;
        require(factory->CreateStrokeStyle(
                    D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                    nullptr, 0, &round),
                "a line");
        for (const auto& [color, width] : {std::pair{how.edge, 2 * (how.width + look::EdgeWidth)}, std::pair{how.line, 2 * how.width}}) {
            ComPtr<ID2D1SolidColorBrush> brush;
            require(target.CreateSolidColorBrush(D2D1::ColorF(color.red / 255.0f, color.green / 255.0f, color.blue / 255.0f), &brush),
                    "a color");
            target.DrawGeometry(path.Get(), brush.Get(), static_cast<float>(width), round.Get());
        }
    });
}

}  // namespace

// The window over one screen.
class SnipView::Pane {
public:
    Pane(SnipView& view, const Sight& sight, bool isUnseen) : view_(view), area_(sight.area) {
        WNDCLASSW description{};
        description.lpfnWndProc = windowProcOf<Pane, &Pane::handle>;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = WindowClass;
        if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throwLastError("RegisterClass");
        }
        window_.reset(CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, WindowClass,
                                      L"", WS_POPUP, area_.left, area_.top, area_.width(), area_.height(), nullptr, nullptr,
                                      description.hInstance, nullptr));
        if (!window_) {
            throwLastError("a window for the snip view");
        }
        const BOOL yes = TRUE;
        DwmSetWindowAttribute(window_.get(), DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
        require(cloak(window_.get(), true), "DWMWA_CLOAK");
        // It stays shown from now on, because that is the only way it is left out of pictures for
        // good. Measured on build 19045, see docs/stage0.md.
        if (!isUnseen) {
            markOutOfPictures(window_.get());
        }
        layers.emplace(sight.device, window_.get(), area_);
        if (!isUnseen) {
            tips.emplace(window_.get());
        }
        automation = std::make_unique<ui::WindowAutomation>(window_.get(), PressMessage, std::wstring(text(Text::SnipToolbar)));
        SetWindowLongPtrW(window_.get(), GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        ShowWindow(window_.get(), SW_SHOWNOACTIVATE);
    }
    ~Pane() {
        SetWindowLongPtrW(window_.get(), GWLP_USERDATA, 0);
        automation.reset();
        tips.reset();
    }
    Pane(const Pane&) = delete;
    Pane& operator=(const Pane&) = delete;

    [[nodiscard]] HWND window() const noexcept { return window_.get(); }
    // Above whatever has come to the top since the last time.
    void raise() const {
        SetWindowPos(window_.get(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
    void reveal() const {
        raise();
        require(cloak(window_.get(), false), "DWMWA_CLOAK");
    }

    [[nodiscard]] const Rect& area() const noexcept { return area_; }

    void showPointer() const {
        using Shape = SnipScene::Pointer;
        const Shape shape = view_.open_ ? view_.open_->scene.pointerShape() : Shape::Arrow;
        SetCursor(shape == Shape::OwnCross ? ownCross : LoadCursorW(nullptr, shape == Shape::Arrow ? IDC_ARROW : IDC_CROSS));
    }

    CrossPointer cross;
    HCURSOR ownCross = nullptr;
    std::optional<ScreenLayers> layers;
    std::optional<ui::Tips> tips;
    std::unique_ptr<ui::WindowAutomation> automation;

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data) {
        switch (message) {
            // The program underneath stays the active one, so its menus stay open.
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
                view_.attempt([&] { view_.mouse(message, {GET_X_LPARAM(data) + area_.left, GET_Y_LPARAM(data) + area_.top}); });
                return 0;
            case WM_SETCURSOR: showPointer(); return TRUE;
            case WM_GETOBJECT: return automation ? automation->answer(wide, data) : 0;
            case PressMessage: view_.attempt([&] { view_.pressed(wide); }); return 0;
            case WM_CAPTURECHANGED:
                // Something else has taken the mouse, such as a question from Windows. Nobody would
                // hear where the button is let go.
                if (view_.open_ && !view_.open_->scene.showsToolbar() && view_.open_->scene.state() == Choosing::State::Open) {
                    view_.hide();
                }
                return 0;
            case WM_DISPLAYCHANGE:
            case WM_DPICHANGED:
                view_.looksAgainAt_ = now();  // not here, because it destroys this window
                return 0;
            default: return DefWindowProcW(window_.get(), message, wide, data);
        }
    }

    SnipView& view_;
    Rect area_;
    Owned<HWND, DestroyWindow> window_;
};

// ---- the thread

SnipView::SnipView(FindSights findSights, Doors doors, Known known, bool isUnseen)
    : findSights_(std::move(findSights)), doors_(std::move(doors)), known_(std::move(known)), isUnseen_(isUnseen) {
    std::promise<void> started;
    auto hasStarted = started.get_future();
    thread_ = std::thread([this, promise = std::move(started)]() mutable { run(std::move(promise)); });
    try {
        hasStarted.get();
    } catch (...) {
        thread_.join();
        throw;
    }
}

SnipView::~SnipView() {
    inbox_->add([this] { isEnding_ = true; });
    thread_.join();
}

void SnipView::run(std::promise<void> started) noexcept {
    // Someone waits for what this thread does, and never for long.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool hasCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    try {
        inbox_.emplace();
        fonts_.emplace();
        toolbarPainter_.emplace();
        panelPainter_.emplace();
        reader_.emplace();
        setUp();
        started.set_value();
    } catch (...) {
        takeDown();
        started.set_exception(std::current_exception());
        isEnding_ = true;
    }
    while (!isEnding_) {
        try {
            loop();
        } catch (const std::exception&) {
            // The graphics chip was reset, or the screens are changing right now. Without the view
            // the shortcut is Windows' own again, so there is always something that takes a snip.
            takeDown();
            looksAgainAt_ = now() + 1s;
        }
    }
    doors_.ready(false);
    takeDown();
    reader_.reset();
    panelPainter_.reset();
    toolbarPainter_.reset();
    fonts_.reset();
    if (hasCom) {
        CoUninitialize();
    }
}

void SnipView::loop() {
    while (!isEnding_) {
        DWORD wait = isDirty_ ? 0 : INFINITE;
        for (const auto& due : {opensAt_, looksAgainAt_, goneAt_, panelDue_, noteUntil_, tipAt_}) {
            wait = due ? std::min(wait, msUntil(*due)) : wait;
        }
        for (const Pending& each : pending_) {
            wait = std::min(wait, msUntil(each.until));
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG message;
        while (!isEnding_ && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        if (std::exchange(hasFailed_, false)) {
            throw std::runtime_error("something of the view failed");
        }
        const Time time = now();
        if (looksAgainAt_ && time >= *looksAgainAt_) {
            looksAgainAt_.reset();
            takeDown();
            setUp();
        }
        if (opensAt_ && time >= *opensAt_) {
            opensAt_.reset();
            start(opensFor_);
            if (!open_) {
                doors_.open(false);  // somebody may be waiting for the snip
            }
        }
        if (goneAt_ && time >= *goneAt_) {
            takeOff();
        }
        deliver();
        if (noteUntil_ && time >= *noteUntil_) {
            dropNote();
        }
        if (tipAt_ && time >= *tipAt_) {
            offerFolder();
        }
        if (isDirty_ || (panelDue_ && time >= *panelDue_)) {
            update();
        }
    }
}

void SnipView::setUp() {
    sights_ = findSights_();
    for (const Sight& sight : sights_) {
        panes_.push_back(std::make_unique<Pane>(*this, sight, isUnseen_));
        handles_.push_back(panes_.back()->window());
    }
    toolbarColors_.reset();
    panel_ = {};
    doors_.ready(!panes_.empty());
    if (!panes_.empty()) {
        rehearse();
    }
}

void SnipView::takeDown() {
    doors_.ready(false);
    isInMenu_ = false;
    hide();
    goneAt_.reset();
    next_.reset();
    handles_.clear();
    panes_.clear();
    sights_.clear();
}

void SnipView::takeAway() noexcept {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, WindowClass, nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) {
            (void)cloak(window, true);
        }
    }
}

// ---- from outside

void SnipView::hear(const KeyAction& action, std::function<void()> done) {
    inbox_->add([this, action, done = std::move(done)]() mutable {
        answer_ = std::move(done);
        attempt([&] { act(action); });
        answer();
    });
}

void SnipView::answer() {
    if (const auto done = std::exchange(answer_, nullptr)) {
        done();
    }
}

void SnipView::open(Purpose purpose) {
    add([this, purpose] { start(purpose); });
}

void SnipView::openLater(std::chrono::milliseconds wait) {
    add([this, wait] {
        opensFor_ = open_ && open_->scene.isRecording() ? Purpose::Recording : Purpose::Snip;
        hide();
        opensAt_ = now() + wait;
    });
}

void SnipView::close() {
    add([this] {
        const bool wasToOpen = std::exchange(opensAt_, std::nullopt).has_value();
        hide();
        if (wasToOpen) {
            doors_.open(false);
        }
    });
}

void SnipView::tell(std::wstring words) {
    add([this, words = std::move(words)] {
        if (open_) {
            showNote(words);
        }
    });
}

void SnipView::know(Known known) {
    add([this, known = std::move(known)] {
        if (known == known_) {
            return;
        }
        const bool isOtherFolder = known.folder != known_.folder;
        if (known.look != known_.look) {
            help_.reset();  // drawn once more, in other colors
            tip_.reset();
        }
        known_ = known;
        if (open_ && isOtherFolder) {
            open_->scene.setFolder(known_.folder);
        }
        isDirty_ = open_.has_value();
        if (isDirty_ && isInMenu_) {
            update();  // the menu has taken over this thread, and would keep it waiting
        }
    });
}

// ---- the keys

void SnipView::act(const KeyAction& action) {
    using Kind = KeyAction::Kind;
    switch (action.kind) {
        case Kind::Prepare: isPrepared_ = true; prepare(); return;
        case Kind::Release: isPrepared_ = false; release(); return;
        case Kind::Snip: start(Purpose::Snip); return;
        default: break;
    }
    if (!open_) {
        return;
    }
    if (isInMenu_) {
        actInMenu(action);
        return;
    }
    dropNote();
    tipAt_.reset();
    const Point before = open_->scene.pointer();
    const auto wish = action.kind == Kind::Color ? open_->scene.copyColor(colorsHere()) : open_->scene.act(action);
    if (open_->scene.pointer() != before) {
        doors_.movePointer(open_->scene.pointer());
        sayWhereItIs();
    }
    handleWish(wish);
    goOnAfter();
}

void SnipView::actInMenu(const KeyAction& action) {
    using Kind = KeyAction::Kind;
    const auto hand = [this](WPARAM key) { PostMessageW(panes_.front()->window(), WM_KEYDOWN, key, 1); };
    switch (action.kind) {
        case Kind::Left: hand(VK_LEFT); return;
        case Kind::Right: hand(VK_RIGHT); return;
        case Kind::Up: hand(VK_UP); return;
        case Kind::Down: hand(VK_DOWN); return;
        case Kind::Choose: hand(VK_RETURN); return;
        case Kind::Close: hand(VK_ESCAPE); return;
        case Kind::Folder:
        case Kind::ExplorerFolder:
            // As the menu itself says beside its lines
            EndMenu();
            handleWish(open_->scene.act(action));
            return;
        default: return;
    }
}

void SnipView::prepare() {
    if (!next_ && !open_ && !panes_.empty()) {
        next_ = makeShot();
        windowsThere_ = findSnipWindows(isOutOfPictures);
    }
}

void SnipView::release() {
    next_.reset();
}

std::shared_ptr<Shot> SnipView::makeShot() {
    return Shot::begin(sights_, *reader_, [this] { add([this] { heardNews(); }); },
                       known_.settings.pointerInSnips ? doors_.drawPointer : Shot::DrawPointer{});
}

// ---- opening and closing

SnipScene::Facts SnipView::factsFor(Purpose purpose) {
    POINT pointer{};
    GetCursorPos(&pointer);
    SnipScene::Facts facts{.screens = {},
                           .windows = windowsThere_,
                           .pointer = {pointer.x, pointer.y},
                           .settings = known_.settings,
                           .folder = known_.folder,
                           .textPercent = known_.look.textPercent,
                           .style = lookOf(known_.settings) == Look::LikeWindows ? ui::windowsStyle(known_.look.highContrast) : ui::pickedStyle(),
                           .measure = [this](std::wstring_view words, int size, int width) { return fonts_->measure(words, size, width); },
                           .isRecording = purpose == Purpose::Recording,
                           .last = last_};
    if (!last_ && known_.areaBefore) {
        facts.last = TakenArea{.area = *known_.areaBefore, .line = {}};
    }
    for (const Sight& sight : sights_) {
        facts.screens.push_back({.area = sight.area, .dpi = sight.dpi});
    }
    return facts;
}

// Loads the fonts and whatever else drawing needs for the first time, or the first snip would wait for it.
void SnipView::rehearse() {
    const SnipScene scene(factsFor(Purpose::Snip));
    (void)toolbarPainter_->paint(scene.toolbar().size, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
        ui::paint(canvas, scene.toolbar(), colors());
    });
    if (const auto panel = scene.panel([](Point, auto&) {})) {
        (void)panelPainter_->paint(panel->layout.size, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
            ui::paint(canvas, panel->layout, colors());
        });
    }
}

void SnipView::start(Purpose purpose) {
    if (open_ || panes_.empty()) {
        return;
    }
    opensAt_.reset();
    isByTouch_ = false;
    const bool wasPrepared = next_ != nullptr;
    auto shot = wasPrepared ? std::exchange(next_, nullptr) : makeShot();
    shot->fix();
    if (!wasPrepared) {
        windowsThere_ = findSnipWindows(isOutOfPictures);
    }

    open_.emplace(Open{.scene = SnipScene(factsFor(purpose)), .shot = std::move(shot), .isFrozen = std::vector<bool>(sights_.size())});
    isToolbarIn_ = false;
    for (std::size_t i = 0; i < panes_.size(); ++i) {
        ScreenLayers& layers = *panes_[i]->layers;
        if (goneAt_) {
            layers.clear();  // the one before was still fading
            letMouseThrough(panes_[i]->window(), false);
        }
        const auto lines = linesFor(sights_[i].dpi);
        layers.setLines(lines);
        layers.fadeDimming(motion::view::DimmingComes.onlyIf(known_.look.animations));
        layers.fadeEdge(motion::staysAt(1));
        panes_[i]->ownCross = panes_[i]->cross.get(lines.line, sights_[i].dpi);
    }
    goneAt_.reset();
    heardNews();  // with Win+Shift before S the pictures are there already
    update();
    if (!isUnseen_) {
        for (const auto& pane : panes_) {
            pane->reveal();
            if (pane->area().contains(open_->scene.pointer())) {
                pane->showPointer();
            }
        }
    }
    owesClosed_ = false;
    if (purpose == Purpose::Snip && known_.seriesUntil && now() < *known_.seriesUntil) {
        tipAt_ = now() + BeforeTip;
    }
    doors_.open(true);
    doors_.hears(true);
}

void SnipView::hide(End end, bool snipComes) {
    if (!open_) {
        return;
    }
    try {
        leave(end);
    } catch (const std::exception&) {
        looksAgainAt_ = now();  // the graphics chip was reset
        goneAt_.reset();
    }
    open_.reset();
    if (!goneAt_) {
        takeOff();
    }
    help_.reset();
    tipAt_.reset();
    showTip();
    if (HWND const before = std::exchange(inFrontBefore_, nullptr); before && !panes_.empty() && GetForegroundWindow() == panes_.front()->window()) {
        SetForegroundWindow(before);
    }
    saidFocus_.reset();
    saidKind_.reset();
    saidRecording_ = false;
    ReleaseCapture();
    isDirty_ = false;
    panelDue_.reset();
    noteUntil_.reset();
    doors_.hears(false);
    // Whoever hears that it is closed shows the card again, and with the snip from before on it that would be
    // wrong for a moment.
    owesClosed_ = snipComes || !pending_.empty();
    if (!owesClosed_) {
        doors_.open(false);
    }
    // With the keys still held the next snip can come at any moment.
    if (isPrepared_) {
        prepare();
    }
}

// The dimming, the edge of the area and the toolbar go as those of Windows' own tool do. Everything else is over
// at once: the screen shows as it is now, and the mouse and the keys are for whatever is there.
void SnipView::leave(End end) {
    namespace view = motion::view;
    if (!known_.look.animations) {
        return;
    }
    if (end != End::WholeScreen) {
        showArea();  // as it was in the end
        showLine();
    }
    const auto& dimming = end == End::WholeScreen ? view::DimmingGoesForFullScreen : view::DimmingGoes;
    const auto& edge = end == End::Area ? view::EdgeGoes : dimming;
    for (std::size_t i = 0; i < panes_.size(); ++i) {
        ScreenLayers& layers = *panes_[i]->layers;
        layers.clearStill();
        layers.fadeDimming(dimming);
        layers.fadeEdge(edge);
        if (isToolbarIn_) {
            layers.moveToolbar(view::ToolbarGoes, view::ToolbarFades);
        }
        if (end == End::WholeScreen) {
            layers.flash(*open_->scene.area(), look::scaled(look::FlashEdge, sights_[i].dpi));
        }
        layers.show();
        goneAt_ = std::max(goneAt_.value_or(Time{}), layers.restsAt());
        letMouseThrough(panes_[i]->window(), true);
        panes_[i]->automation->update({});  // nor is there anything left for Narrator
        if (panes_[i]->tips) {
            panes_[i]->tips->hide();
        }
    }
}

// It stays shown, only cloaked, see Pane.
void SnipView::takeOff() {
    goneAt_.reset();
    for (const auto& pane : panes_) {
        (void)cloak(pane->window(), true);
        letMouseThrough(pane->window(), false);
    }
    try {
        for (const auto& pane : panes_) {
            pane->layers->clear();
            pane->layers->show();
        }
    } catch (const std::exception&) {
        looksAgainAt_ = now();  // the graphics chip was reset. Whatever it was, it is off the screen
    }
}

void SnipView::finish() {
    const SnipScene& scene = open_->scene;
    const Rect area = scene.area().value_or(Rect{});
    const bool isRecording = scene.isRecording();
    const bool isFullScreen = scene.kind() == SnipKind::FullScreen;
    const bool isByHand = scene.kind() == SnipKind::Freeform;
    std::vector<Point> line;
    if (isByHand) {
        line.assign(scene.line().begin(), scene.line().end());
    }
    auto shot = open_->shot;
    if (isRecording && !area.empty()) {
        doors_.recordingComes();
    }
    hide(area.empty() || isByHand ? End::Usual : isFullScreen ? End::WholeScreen : End::Area, !area.empty() && !isRecording);
    if (area.empty()) {
        return;
    }
    last_ = TakenArea{.area = area, .line = line};
    if (isRecording) {
        // The GIF comes from one screen, the one that shows most of it.
        const auto most = std::ranges::max_element(sights_, {}, [&](const Sight& sight) {
            const Rect here = area.intersected(sight.area);
            return static_cast<std::int64_t>(here.width()) * here.height();
        });
        doors_.record(area.intersected(most->area));
        return;
    }
    pending_.push_back({.shot = std::move(shot), .area = area, .line = std::move(line), .isByTouch = isByTouch_, .until = now() + LongestWait});
    deliver();
}

// Mostly at once. If the mouse was quicker than the pictures, the snip waits for them. It is never
// cut from the screen as it is by then.
void SnipView::deliver() {
    for (auto each = pending_.begin(); each != pending_.end();) {
        const bool isThere = each->shot->has(each->area);
        if (!isThere && now() < each->until) {
            each->shot->letGo();
            ++each;
            continue;
        }
        // First out of the list. If there is no memory for it, it is lost, but nothing waits for it for good.
        const Pending one = std::move(*each);
        each = pending_.erase(each);
        if (isThere) {
            doors_.taken({.picture = std::make_shared<const Image>(one.shot->cut(one.area, one.line)), .where = one.area, .isByTouch = one.isByTouch});
        }
    }
    if (pending_.empty() && std::exchange(owesClosed_, false)) {
        doors_.open(false);
    }
}

void SnipView::heardNews() {
    if (!open_) {
        return;
    }
    for (std::size_t i = 0; i < panes_.size(); ++i) {
        if (!open_->isFrozen[i]) {
            if (const auto picture = open_->shot->picture(i)) {
                panes_[i]->layers->setPicture(picture.get());
                open_->isFrozen[i] = true;
            }
        }
    }
    open_->shot->letGo();
    isDirty_ = true;
    if (!open_->isHeld && std::ranges::all_of(open_->isFrozen, std::identity{})) {
        open_->isHeld = true;
        takeKeys();
    }
}

// While a program with more rights is in front, such as an administrator's, Windows keeps every key from us,
// also the Esc that closes the view. Then the view comes to the front itself, which Windows allows after a
// click or one of our other shortcuts. Not before the pictures are held, because an open menu closes then.
void SnipView::takeKeys() {
    HWND const front = GetForegroundWindow();
    if (!isUnseen_ && front && hasMoreRights(front) && SetForegroundWindow(panes_.front()->window())) {
        inFrontBefore_ = front;
    }
}

// ---- the mouse

void SnipView::mouse(UINT message, Point at) {
    if (!open_ || isInMenu_) {
        return;
    }
    SnipScene& scene = open_->scene;
    scene.moveTo(at);
    if (message == WM_LBUTTONDOWN || message == WM_RBUTTONUP) {
        dropNote();
        tipAt_.reset();
    }
    std::optional<SnipScene::Wish> wish;
    switch (message) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            isByTouch_ = isFromTouch(GetMessageExtraInfo());
            // An area can go on over other screens, and the button may be let go anywhere.
            SetCapture(panes_.front()->window());
            scene.press();
            break;
        case WM_LBUTTONUP: {
            const bool hadTip = scene.tip().has_value();  // only if that was where the button went down
            wish = scene.release();
            isTipUsed_ = hadTip && !scene.tip();
            ReleaseCapture();
            break;
        }
        case WM_RBUTTONUP: wish = scene.pressRight(); break;
        default:
            // While the button is held Windows doesn't ask which pointer to show, and another screen may need
            // another size.
            for (const auto& pane : panes_) {
                if (scene.state() == Choosing::State::Open && !scene.showsToolbar() && pane->area().contains(at)) {
                    pane->showPointer();
                }
            }
            break;
    }
    handleWish(wish);
    goOnAfter();
}

void SnipView::handleWish(const std::optional<SnipScene::Wish>& wish) {
    if (!wish) {
        return;
    }
    if (wish->what == Do::SayNoLastArea) {
        showNote(std::wstring(text(Text::NoLastArea)));
        return;
    }
    const auto opensSomething = {Do::FolderMenu, Do::DelayMenu, Do::ToolbarMenu, Do::ChooseFolder};
    if (std::ranges::find(opensSomething, wish->what) == opensSomething.end()) {
        if (wish->what == Do::KeepPanel) {
            known_.settings.showPanel = open_->scene.settings().showPanel;
        }
        doors_.wished(*wish);
        return;
    }
    update();  // so that the button isn't left as it was before the click
    isInMenu_ = true;  // and so the keys are for that
    answer();  // the menu can stay open for as long as anyone likes, and that is no fault
    doors_.ask(*wish, panes_.front()->window());
    isInMenu_ = false;
    if (open_) {
        // As the menu closes, Windows brings up the window that is in front. One that is always on top would lie
        // over the view then, and nothing could be snipped there.
        for (const auto& pane : panes_) {
            pane->raise();
        }
        doors_.hears(true);
        POINT pointer{};
        GetCursorPos(&pointer);
        open_->scene.moveTo({pointer.x, pointer.y});
    }
}

void SnipView::goOnAfter() {
    if (!open_) {
        return;  // a menu has closed it
    }
    switch (open_->scene.state()) {
        case Choosing::State::Done: finish(); break;
        case Choosing::State::Closed: hide(); break;
        default: isDirty_ = true; break;
    }
}

// ---- what there is to see

ScreenLayers::Lines SnipView::linesFor(unsigned dpi) const {
    const look::Color line = known_.settings.useAccent ? known_.look.accent : look::rgb(0xFFFFFF);
    return {.line = line,
            .edge = look::edgeBeside(line),
            .width = look::scaled(look::LineWidth, dpi),
            .likeWindows = lookOf(known_.settings) == Look::LikeWindows ? static_cast<int>(dpi * 100 / USER_DEFAULT_SCREEN_DPI) : 0};
}

void SnipView::update() {
    isDirty_ = false;
    if (!open_) {
        return;
    }
    showArea();
    for (const auto& pane : panes_) {
        pane->layers->guide(open_->scene.guides());
    }
    showLine();
    showToolbar();
    showNames();
    showPanel();
    showHelp();
    showTip();
    for (const auto& pane : panes_) {
        pane->layers->show();
    }
}

void SnipView::showArea() {
    const SnipScene& scene = open_->scene;
    // Freeform has its line, and stays dimmed until that is closed.
    const auto area = scene.kind() == SnipKind::Freeform ? std::nullopt : scene.area();
    for (const auto& pane : panes_) {
        pane->layers->dim(area, true, scene.kind() == SnipKind::Window);
    }
}

void SnipView::showToolbar() {
    const SnipScene& scene = open_->scene;
    const Rect place = scene.toolbarPlace();
    const ui::Pointed pointed{.button = scene.hoveredButton(), .pressed = scene.isButtonPressed(), .focused = scene.focusedButton()};
    const bool isDrawn = toolbarColors_ && toolbarColors_->accent == known_.look.accent &&
                         toolbarColors_->palette == known_.look.apps && toolbar_ == scene.toolbar() && pointed_ == pointed;
    if (!isDrawn && scene.showsToolbar()) {
        const Image& picture =
            toolbarPainter_->paint(scene.toolbar().size, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
                ui::paint(canvas, scene.toolbar(), colors(), pointed);
            });
        // On every screen, since the next time it may be on another one.
        for (const auto& pane : panes_) {
            pane->layers->drawToolbar(picture);
        }
        toolbar_ = scene.toolbar();
        pointed_ = pointed;
        toolbarColors_ = colors();
    }
    const bool isIn = scene.showsToolbar();
    const bool wasIn = std::exchange(isToolbarIn_, isIn);
    for (const auto& pane : panes_) {
        if (isIn) {
            pane->layers->placeToolbar(Point{place.left, place.top});
        }
        if (isIn != wasIn) {
            // Clicks count where it will be, from the first moment.
            using namespace motion::view;
            const bool moves = known_.look.animations;
            pane->layers->moveToolbar((isIn ? ToolbarComes : ToolbarGoes).onlyIf(moves), (isIn ? ToolbarIsSolid : ToolbarFadesForArea).onlyIf(moves));
        }
    }
}

// Tooltips, and what Narrator knows and says.
void SnipView::showNames() {
    const SnipScene& scene = open_->scene;
    const Rect place = scene.toolbarPlace();
    for (const auto& pane : panes_) {
        const bool isHere = scene.showsToolbar() && pane->area().contains({place.left, place.top});
        const Rect& screen = pane->area();
        std::vector<ui::Tips::Tip> tips;
        std::vector<ui::WindowAutomation::Item> items;
        for (const auto& button : isHere ? scene.toolbar().buttons : std::vector<ui::ToolbarLayout::ButtonPlace>{}) {
            const Rect where = button.place.moved(place.left - screen.left, place.top - screen.top);
            const std::wstring name = ui::nameOf(button);
            const std::wstring key = ui::keyOf(button.button);
            tips.push_back({.place = where, .words = key.empty() ? name : text(Text::TooltipWithShortcut, {name, key})});
            items.push_back({.name = name, .value = {}, .isButton = true, .isChosen = button.isChosen, .place = where});
        }
        if (pane->tips) {
            pane->tips->setDark(known_.look.darkApps);
            pane->tips->set(std::move(tips));
        }
        if (const auto& tip = scene.tip(); isHere && tip) {
            // In the order of ui::TipLayout::Part
            for (const auto& [part, name] : {std::pair(tip->button, tip->buttonWords), std::pair(tip->close, std::wstring(text(Text::Close)))}) {
                items.push_back({.name = name, .value = {}, .isButton = true, .isChosen = false, .place = part.moved(tip->place.left - screen.left, tip->place.top - screen.top)});
            }
        }
        if (scene.showsToolbar()) {
            pane->automation->update(std::move(items));
        }
    }
    const auto& speaker = *panes_.front()->automation;
    if (const auto focused = scene.focusedButton(); focused != saidFocus_) {
        saidFocus_ = focused;
        if (focused) {
            speaker.say(ui::nameOf(scene.toolbar().buttons[*focused]));
        }
    }
    if (scene.kind() != saidKind_ || scene.isRecording() != saidRecording_) {
        saidKind_ = scene.kind();
        saidRecording_ = scene.isRecording();
        // What becomes of the area counts more than its shape.
        const auto isMeant = [&](const ui::ToolbarLayout::ButtonPlace& each) {
            return each.isChosen && (!scene.isRecording() || each.button == ui::ToolbarButton::Gif);
        };
        const auto chosen = std::ranges::find_if(scene.toolbar().buttons, isMeant);
        if (chosen != scene.toolbar().buttons.end()) {
            speaker.say(ui::nameOf(*chosen));
        }
    }
}

void SnipView::pressed(std::size_t button) {
    if (!open_ || isInMenu_) {
        return;
    }
    SnipScene& scene = open_->scene;
    const std::size_t buttons = scene.toolbar().buttons.size();
    if (button < buttons) {
        handleWish(scene.pressButton(button));
    } else if (scene.tip()) {
        isTipUsed_ = true;
        handleWish(scene.pressTip(static_cast<ui::TipLayout::Part>(button - buttons)));
    }
    goOnAfter();
}

// After an arrow key, for someone who can't see the lines.
void SnipView::sayWhereItIs() const {
    const SnipScene& scene = open_->scene;
    const auto area = scene.area();
    const auto words = area ? text(Text::AreaSize, {std::to_wstring(area->width()), std::to_wstring(area->height())})
                            : std::to_wstring(scene.pointer().x) + L", " + std::to_wstring(scene.pointer().y);
    panes_.front()->automation->say(words);
}

// What the frozen picture says, and never the screen as it goes on. Nothing as long as it isn't there.
SnipScene::ColorsAround SnipView::colorsHere() const {
    for (std::size_t i = 0; i < sights_.size(); ++i) {
        const Rect& screen = sights_[i].area;
        if (screen.contains(open_->scene.pointer())) {
            if (const auto pixels = open_->shot->pixels(i)) {
                return [pixels, corner = Point{screen.left, screen.top}](Point at, SnipScene::Colors& colors) {
                    colorsAround(*pixels, {at.x - corner.x, at.y - corner.y}, ui::PanelFacts::Side, colors);
                };
            }
        }
    }
    return {};
}

void SnipView::showPanel() {
    panelDue_.reset();
    const auto panel = open_->scene.panel(colorsHere());
    if (panel && panel->layout != panel_) {
        const Time time = now();
        const bool isOtherSize = panel->layout.size != panel_.size;
        if (isOtherSize || time - panelDrawn_ >= BetweenPanels) {
            const Image& picture = panelPainter_->paint(panel->layout.size, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
                ui::paint(canvas, panel->layout, colors());
            });
            for (const auto& pane : panes_) {
                pane->layers->drawPanel(picture);
            }
            panel_ = panel->layout;
            panelDrawn_ = time;
        } else {
            panelDue_ = panelDrawn_ + BetweenPanels;
        }
    }
    for (const auto& pane : panes_) {
        pane->layers->placePanel(panel ? std::optional(Point{panel->place.left, panel->place.top}) : std::nullopt);
    }
}

// These too are only drawn when they come.
void SnipView::showHelp() {
    const auto& help = open_->scene.help();
    if (help == help_) {
        return;
    }
    if (help) {
        ui::Painter painter;
        const Image& picture = painter.paint({help->place.width(), help->place.height()}, *fonts_,
                                             [&](const ui::Canvas& canvas, ID2D1RenderTarget&) { ui::paint(canvas, *help, colors()); });
        for (const auto& pane : panes_) {
            if (!pane->area().intersected(help->place).empty()) {
                pane->layers->drawHelp(picture);
                pane->layers->placeHelp(Point{help->place.left, help->place.top});
            }
        }
        panes_.front()->automation->say(ui::spoken(open_->scene.helpKeys()));
    } else {
        for (const auto& pane : panes_) {
            pane->layers->placeHelp(std::nullopt);
        }
    }
    help_ = help;
}

void SnipView::offerFolder() {
    tipAt_.reset();
    if (!open_ || isInMenu_ || noteUntil_) {
        return;
    }
    open_->scene.offerFolder();
    if (const auto& tip = open_->scene.tip()) {
        isTipUsed_ = false;
        tipSince_ = now();
        isDirty_ = true;
        for (const auto& pane : panes_) {
            pane->layers->fadeTip(motion::hint::Comes.onlyIf(known_.look.animations));
        }
        panes_.front()->automation->say(tip->titleWords + L" " + tip->saidWords);
    }
}

// Also right after the view is closed, for it goes with that.
void SnipView::showTip() {
    if (!tipSince_) {
        return;
    }
    if (!open_ || !open_->scene.tip()) {
        const Time since = *std::exchange(tipSince_, std::nullopt);
        tip_.reset();
        if (open_) {  // or all of it goes anyway
            for (const auto& pane : panes_) {
                pane->layers->placeTip(std::nullopt);
            }
        }
        doors_.tipSeen(isTipUsed_ || now() - since >= LongForATip);
        return;
    }
    const SnipScene& scene = open_->scene;
    const auto part = scene.hoveredPart();
    Tip tip{.layout = *scene.tip(), .pointed = {.button = part ? std::optional(static_cast<std::size_t>(*part)) : std::nullopt, .pressed = scene.isPartPressed(), .focused = {}}};
    if (tip == tip_) {
        return;
    }
    const Rect& place = tip.layout.place;
    ui::Painter painter;
    const Image& picture = painter.paint({place.width(), place.height()}, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
        ui::paint(canvas, tip.layout, colors(), tip.pointed);
    });
    for (const auto& pane : panes_) {
        if (!pane->area().intersected(place).empty()) {
            pane->layers->drawTip(picture);
            pane->layers->placeTip(Point{place.left, place.top});
        }
    }
    tip_ = std::move(tip);
}

// Only drawn when it comes, so that nothing has to be kept ready for it.
void SnipView::showNote(std::wstring words) {
    const SnipScene::Note note = open_->scene.note(std::move(words));
    ui::Painter painter;
    const Image& picture =
        painter.paint(note.layout.size, *fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) { ui::paint(canvas, note.layout, colors()); });
    for (const auto& pane : panes_) {
        pane->layers->drawNote(picture);
        pane->layers->placeNote(Point{note.place.left, note.place.top});
    }
    constexpr Time Long = 3s;
    noteUntil_ = now() + Long;
    isDirty_ = true;
    panes_.front()->automation->say(note.layout.words);
}

void SnipView::dropNote() {
    if (std::exchange(noteUntil_, std::nullopt)) {
        for (const auto& pane : panes_) {
            pane->layers->placeNote(std::nullopt);
        }
        isDirty_ = true;
    }
}

void SnipView::showLine() {
    const auto line = open_->scene.line();
    std::size_t& drawn = open_->lineDrawn;
    if (line.size() < 2 || line.size() < drawn) {
        for (const auto& pane : panes_) {
            pane->layers->removeFreeform();
        }
        drawn = 0;
        if (line.size() < 2) {
            return;
        }
    }
    if (line.size() == drawn) {
        return;
    }
    // Only what is new, but with the points before it, whose ends it covers.
    const std::size_t from = drawn > 2 ? drawn - 2 : 0;
    for (std::size_t i = 0; i < panes_.size(); ++i) {
        const auto how = linesFor(sights_[i].dpi);
        const Rect part = boundsOf(line.subspan(from), 2 * (how.width + look::EdgeWidth) + 2).intersected(sights_[i].area);
        if (!part.empty()) {
            panes_[i]->layers->drawFreeform(paintLine(line, part, how, *fonts_), {part.left, part.top});
        }
    }
    drawn = line.size();
}

}  // namespace snip::view
