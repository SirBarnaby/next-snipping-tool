#include "recorder/editor/window/FrameStrip.h"

#include "recorder/Background.h"
#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "text/Text.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace snip::recorder::editor {
namespace {

using namespace std::chrono_literals;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::UI::Core::CoreCursorType;
using xaml::Controls::ListViewItem;

// As in Markup.h, which a test compares.
constexpr double PictureWidth = 96;
constexpr double PictureHeight = 72;
constexpr double ItemPadding = 4;
constexpr double ItemWidth = PictureWidth + 2 * ItemPadding;
constexpr double EndWidth = 32;
constexpr double EndMark = 8;
constexpr double EndGap = 4;  // between the mark and the frames
constexpr double ScrollBar = 24;
constexpr double TimeHeight = 20;  // of the time below a frame, at the usual text size

constexpr std::size_t PicturesKept = 400;  // about 10 MB at 100% scaling
constexpr std::size_t MostSingleSteps = 200;
constexpr auto ScrollStep = 16ms;

IInspectable numbered(std::size_t frame) { return winrt::box_value(static_cast<std::uint32_t>(frame)); }

}  // namespace

FrameStrip::FrameStrip(const xaml::FrameworkElement& window, EditorModel& model, Change change, const Later& later)
    : model_(model),
      change_(std::move(change)),
      later_(later),
      row_(part<xaml::Controls::Grid>(window, L"StripRow")),
      list_(part<xaml::Controls::ListView>(window, L"Strip")),
      start_(part<Thumb>(window, L"TrimStart")),
      end_(part<Thumb>(window, L"TrimEnd")),
      over_(part<xaml::Controls::Canvas>(window, L"OverStrip")),
      cutBefore_(part<xaml::Shapes::Rectangle>(window, L"CutBefore")),
      cutAfter_(part<xaml::Shapes::Rectangle>(window, L"CutAfter")),
      heldEnd_(part<xaml::Shapes::Rectangle>(window, L"HeldEnd")),
      playing_(part<xaml::Shapes::Rectangle>(window, L"PlayingFrame")),
      maker_(
          PicturesKept,
          [this, later] {
              if (!isTold_.exchange(true)) {  // once for all that come until then
                  later([this] {
                      isTold_ = false;
                      fillAll();
                  });
              }
          },
          workInTheBackground) {
    setCount(model_.clip().frames.size());
    bindList();
    bindEnd(TrimEnd::Start);
    bindEnd(TrimEnd::End);
    scrollTimer_.Interval(ScrollStep);
    scrollTimer_.Tick([this](const auto&, const auto&) { scrollOn(); });
}

void FrameStrip::bindList() {
    AutomationProperties::SetName(list_, text(Text::FrameStrip));
    list_.ContainerContentChanging([this](const auto&, const xaml::Controls::ContainerContentChangingEventArgs& change) {
        if (change.InRecycleQueue()) {
            shown_.erase(winrt::get_abi(change.ItemContainer()));
        } else {
            fill(change.ItemContainer(), static_cast<std::size_t>(change.ItemIndex()));
            wantPicturesSoon();
        }
        change.Handled(true);
    });
    list_.SelectionChanged([this](const auto&, const auto& change) { hearSelection(change); });
    list_.Loaded([this](const auto&, const auto&) {
        scroller_ = findInside<xaml::Controls::ScrollViewer>(list_);
        scroller_.ViewChanged([this](const auto&, const auto&) {
            showEnds();
            wantPicturesSoon();
        });
        // If nobody takes such a click, the list gives the focus to the first thing in it, which is
        // the start of the GIF. The next arrow key would cut off a frame.
        const auto ground = xaml::Media::VisualTreeHelper::GetChild(scroller_, 0).as<xaml::UIElement>();
        ground.PointerPressed([this](const auto&, const auto& pointer) {
            pointer.Handled(true);
            if (clickedBeside_) {
                clickedBeside_();
            }
        });
        refresh();
    });
    list_.SizeChanged([this](const auto&, const xaml::SizeChangedEventArgs& change) {
        // What was in view stays in view when the window gets narrower.
        StripPlace before = place();
        before.width = change.PreviousSize().Width;
        const double left = before.leftOf(model_.current());
        if (left >= 0 && left + ItemWidth <= before.width) {
            bringIntoView(model_.current());
        }
        showEnds();
        wantPicturesSoon();
    });
}

void FrameStrip::bindEnd(TrimEnd end) {
    const Thumb& thumb = thumbOf(end);
    AutomationProperties::SetName(thumb, text(end == TrimEnd::Start ? Text::TrimStart : Text::TrimEnd));
    AutomationProperties::SetHelpText(thumb, text(Text::TrimHelp));
    // The thumb keeps the pointer for itself, so these come although they were handled.
    const auto hear = [&](const xaml::RoutedEvent& event, auto what) {
        thumb.AddHandler(event,
                         winrt::box_value(xaml::Input::PointerEventHandler(
                             [what](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) { what(pointer); })),
                         true);
    };
    hear(xaml::UIElement::PointerPressedEvent(), [this, end](const auto& pointer) { beginDrag(end, pointer); });
    hear(xaml::UIElement::PointerMovedEvent(), [this](const auto& pointer) {
        if (drag_) {
            drag(pointer.GetCurrentPoint(list_).Position().X);
        }
    });
    // Letting go makes the thumb give up the pointer itself, so both of these mean the same.
    const auto letGo = [this](const auto&) {
        if (drag_) {
            dropEnd(true);
            controls::showCursor(CoreCursorType::Arrow);
        }
    };
    hear(xaml::UIElement::PointerReleasedEvent(), letGo);
    hear(xaml::UIElement::PointerCaptureLostEvent(), letGo);
    hear(xaml::UIElement::PointerEnteredEvent(), [this](const auto&) {
        if (model_.mode() == Mode::Usual) {
            controls::showCursor(CoreCursorType::SizeWestEast);
        }
    });
    hear(xaml::UIElement::PointerExitedEvent(), [this](const auto&) {
        if (!drag_) {
            controls::showCursor(CoreCursorType::Arrow);
        }
    });
    thumb.LostFocus([this](const auto&, const auto&) {
        if (!focusedEnd()) {
            settle();
        }
    });
}

// ---- What shows ----

void FrameStrip::refresh() {
    setCount(model_.clip().frames.size());
    wantPictures();
    select();
    follow();
}

void FrameStrip::follow() {
    showEnds();
    if (!drag_) {
        bringIntoView(model_.current());
    }
}

void FrameStrip::fit(int textPercent) {
    row_.Height(PictureHeight + 2 * ItemPadding + TimeHeight * textPercent / 100 + ScrollBar);
    shown_.clear();
    refresh();
}

// All items are alike, and what they show depends only on their place. So it is enough that there
// are as many as frames.
void FrameStrip::setCount(std::size_t count) {
    const std::size_t now = items_ ? items_.Size() : 0;
    if (items_ && now == count) {
        return;
    }
    isSelecting_ = true;
    if (!items_ || std::max(now, count) - std::min(now, count) > MostSingleSteps) {
        const double scrolled = scroller_ ? scroller_.HorizontalOffset() : 0;
        std::vector<IInspectable> numbers;
        numbers.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            numbers.push_back(numbered(i));
        }
        items_ = winrt::single_threaded_observable_vector(std::move(numbers));
        list_.ItemsSource(items_);
        if (scroller_) {
            list_.UpdateLayout();
            scroller_.ChangeView(scrolled, nullptr, nullptr, true);
        }
    } else {
        for (std::size_t i = now; i < count; ++i) {
            items_.Append(numbered(i));
        }
        for (std::size_t i = now; i > count; --i) {
            items_.RemoveAtEnd();
        }
    }
    isSelecting_ = false;
}

xaml::Controls::ItemsStackPanel FrameStrip::panel() const {
    return list_.ItemsPanelRoot().try_as<xaml::Controls::ItemsStackPanel>();
}

void FrameStrip::fillAll() {
    const auto items = panel();
    if (!items) {
        return;
    }
    for (int i = std::max(items.FirstCacheIndex(), 0); i <= items.LastCacheIndex(); ++i) {
        if (const auto item = list_.ContainerFromIndex(i).try_as<Item>()) {
            fill(item, static_cast<std::size_t>(i));
        }
    }
}

void FrameStrip::fill(const Item& item, std::size_t frame) {
    const auto& frames = model_.clip().frames;
    const auto parts = item.ContentTemplateRoot().try_as<xaml::Controls::Grid>();
    if (!parts || frame >= frames.size()) {
        return;
    }
    const winrt::hstring time(text(Text::FrameSeconds, {secondsWords(frames[frame].delay, decimalPoint())}));
    const auto words = parts.Children().GetAt(1).as<xaml::Controls::TextBlock>();
    if (words.Text() != time) {
        words.Text(time);
    }
    if (const std::wstring name = frameName(frame, frames.size(), frames[frame].delay, decimalPoint());
        AutomationProperties::GetName(item) != name) {
        AutomationProperties::SetName(item, name);
    }
    showPicture(item, frame);
}

void FrameStrip::showPicture(const Item& item, std::size_t frame) {
    const PictureMaker::Picture picture = maker_.find(wantedFor(frame));
    PictureMaker::Picture& shown = shown_[winrt::get_abi(item)];
    if (picture && picture == shown) {
        return;
    }
    const auto image = item.ContentTemplateRoot().as<xaml::Controls::Grid>().Children().GetAt(0).as<xaml::Controls::Image>();
    if (picture) {
        xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
        controls::copyInto(bitmap, *picture);
        image.Source(bitmap);
    } else {
        image.Source(nullptr);  // rather none than a wrong one
    }
    shown = picture;
}

std::size_t FrameStrip::picturesShown() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(shown_, [](const auto& each) { return each.second != nullptr; }));
}

PictureMaker::Wanted FrameStrip::wantedFor(std::size_t frame) const {
    return {.frame = model_.clip().frames[frame], .before = std::nullopt};
}

void FrameStrip::wantPicturesSoon() {
    if (!std::exchange(isAsking_, true)) {
        later_([this] { wantPictures(); });
    }
}

// First what is in view, then what comes next to it.
void FrameStrip::wantPictures() {
    isAsking_ = false;
    const auto items = panel();
    if (!items || !list_.XamlRoot()) {
        return;
    }
    const View& view = model_.clip().view;
    const double pixel = 1 / list_.XamlRoot().RasterizationScale();
    std::vector<PictureMaker::Wanted> wanted;
    const int count = static_cast<int>(model_.clip().frames.size());
    const auto add = [&](int first, int last) {
        for (int i = std::max(first, 0); i <= std::min(last, count - 1); ++i) {
            wanted.push_back(wantedFor(static_cast<std::size_t>(i)));
        }
    };
    if (items.FirstVisibleIndex() >= 0) {
        add(items.FirstVisibleIndex(), items.LastVisibleIndex());
        add(items.LastVisibleIndex() + 1, items.LastCacheIndex());
        add(items.FirstCacheIndex(), items.FirstVisibleIndex() - 1);
    }
    maker_.want({.store = model_.clip().store,
                 .view = view,
                 .size = PicturePlace(view, PictureWidth, PictureHeight, pixel).pixels()},
                std::move(wanted));
    fillAll();
}

// ---- Which frames are chosen ----

std::vector<FrameRange> FrameStrip::selectedInList() const {
    std::vector<FrameRange> selected;
    for (const auto& range : list_.SelectedRanges()) {
        selected.push_back({.first = static_cast<std::size_t>(range.FirstIndex()), .count = range.Length()});
    }
    return selected;
}

void FrameStrip::select() {
    // While it plays a mark goes along, which Narrator doesn't have to read out.
    const std::vector<FrameRange> wanted = model_.isPlaying() ? std::vector<FrameRange>{} : model_.selection();
    if (model_.isTrimming() || selectedInList() == wanted) {
        return;
    }
    // The list gives the focus to what is selected, but an end that was moved keeps it.
    const std::optional<TrimEnd> end = focusedEnd();
    isSelecting_ = true;
    list_.DeselectRange({0, static_cast<std::uint32_t>(items_.Size())});
    for (const FrameRange& range : wanted) {
        list_.SelectRange({static_cast<int>(range.first), static_cast<std::uint32_t>(range.count)});
    }
    isSelecting_ = false;
    if (end) {
        thumbOf(*end).Focus(xaml::FocusState::Programmatic);
    }
}

void FrameStrip::hearSelection(const xaml::Controls::SelectionChangedEventArgs& change) {
    if (isSelecting_) {
        return;
    }
    // The large picture shows the frame that was added, or the one that the keyboard is at.
    std::size_t current = focusedFrame().value_or(model_.current());
    if (change.AddedItems().Size() == 1) {
        current = winrt::unbox_value<std::uint32_t>(change.AddedItems().GetAt(0));
    }
    change_([this, chosen = selectedInList(), current] { model_.choose(chosen, current); });
}

std::optional<std::size_t> FrameStrip::focusedFrame() const {
    if (!list_.XamlRoot()) {
        return std::nullopt;
    }
    const auto item = xaml::Input::FocusManager::GetFocusedElement(list_.XamlRoot()).try_as<ListViewItem>();
    const int index = item ? list_.IndexFromContainer(item) : -1;
    return index < 0 ? std::nullopt : std::optional(static_cast<std::size_t>(index));
}

std::optional<TrimEnd> FrameStrip::focusedEnd() const {
    const auto focused = list_.XamlRoot() ? xaml::Input::FocusManager::GetFocusedElement(list_.XamlRoot()) : nullptr;
    if (focused && focused == start_) {
        return TrimEnd::Start;
    }
    return focused && focused == end_ ? std::optional(TrimEnd::End) : std::nullopt;
}

bool FrameStrip::moveFocus(bool back) {
    const auto end = focusedEnd();
    if (!end && focusedFrame()) {
        // The list makes an end only when it comes into view.
        if (scroller_) {
            scroller_.ChangeView(back ? 0 : scroller_.ScrollableWidth(), nullptr, nullptr, true);
            list_.UpdateLayout();
        }
        return thumbOf(back ? TrimEnd::Start : TrimEnd::End).Focus(xaml::FocusState::Keyboard);
    }
    if (end && back == (*end == TrimEnd::End)) {
        dropEnd(true);
        bringIntoView(model_.current());
        list_.UpdateLayout();
        const auto item = list_.ContainerFromIndex(static_cast<int>(model_.current())).try_as<ListViewItem>();
        return item && item.Focus(xaml::FocusState::Keyboard);
    }
    return false;
}

// ---- Scrolling ----

StripPlace FrameStrip::place() const {
    return {.frames = model_.clip().frames.size(),
            .frameWidth = ItemWidth,
            .before = EndWidth,
            .scrolled = scroller_ ? scroller_.HorizontalOffset() : 0,
            .width = list_.ActualWidth()};
}

// As little as it takes. While it plays by a whole view, or it would never stand still.
void FrameStrip::bringIntoView(std::size_t frame) {
    if (!scroller_) {
        return;
    }
    const StripPlace strip = place();
    const double left = strip.leftOf(frame);
    const double right = left + ItemWidth;
    if (left >= 0 && right <= strip.width) {
        return;
    }
    const bool atLeft = left < 0 || model_.isPlaying();
    // Next to the first and the last frame the end shows too.
    const double first = frame == 0 ? 0 : strip.scrolled + left;
    const double last = strip.scrolled + right - strip.width + (frame + 1 == strip.frames ? EndWidth : 0);
    scroller_.ChangeView(atLeft ? first : last, nullptr, nullptr, true);
}

// ---- The two ends ----

void FrameStrip::showEnds() {
    const StripPlace strip = place();
    const FrameRange kept = model_.kept();
    const bool isTrimming = model_.isTrimming() || drag_;
    const double from = strip.leftOf(kept.first);
    const double to = strip.leftOf(kept.first + kept.count);
    const auto cover = [&](const xaml::Shapes::Rectangle& cut, double left, double right) {
        left = std::max(left, 0.0);
        right = std::min(right, strip.width);
        xaml::Controls::Canvas::SetLeft(cut, left);
        cut.Width(std::max(right - left, 0.0));
        cut.Height(over_.ActualHeight());
        cut.Visibility(visibleIf(isTrimming));
    };
    cover(cutBefore_, strip.leftOf(0), from);
    cover(cutAfter_, to, strip.leftOf(strip.frames));

    std::optional<TrimEnd> held;
    if (isTrimming) {
        held = drag_ ? std::optional(drag_->end) : focusedEnd();
    }
    heldEnd_.Visibility(visibleIf(held.has_value()));
    if (held) {
        xaml::Controls::Canvas::SetLeft(heldEnd_, *held == TrimEnd::Start ? from - EndGap - EndMark : to + EndGap);
    }
    start_.Opacity(held == TrimEnd::Start ? 0 : 1);
    end_.Opacity(held == TrimEnd::End ? 0 : 1);

    playing_.Visibility(visibleIf(model_.isPlaying()));
    xaml::Controls::Canvas::SetLeft(playing_, strip.leftOf(model_.current()) + ItemPadding);
}

std::size_t FrameStrip::frameAt(TrimEnd end) const noexcept {
    const FrameRange kept = model_.kept();
    return end == TrimEnd::Start ? kept.first : kept.first + kept.count - 1;
}

void FrameStrip::beginDrag(TrimEnd end, const xaml::Input::PointerRoutedEventArgs& pointer) {
    if (model_.mode() != Mode::Usual) {
        return;
    }
    const Thumb& thumb = thumbOf(end);
    thumb.Focus(xaml::FocusState::Pointer);
    const double x = pointer.GetCurrentPoint(list_).Position().X;
    const StripPlace strip = place();
    drag_ = {.end = end, .grabbed = x - strip.leftOf(end == TrimEnd::Start ? 0 : strip.frames), .x = x};
    thumb.CapturePointer(pointer.Pointer());
    drag(x);
    scrollTimer_.Start();
}

void FrameStrip::drag(double x) {
    drag_->x = x;
    const StripPlace strip = place();
    const double at = x - drag_->grabbed;
    const std::size_t frame = drag_->end == TrimEnd::Start ? strip.firstFrom(at) : strip.lastUntil(at);
    if (frame != frameAt(drag_->end)) {
        change_([&] { model_.dragTrim(drag_->end, frame); });
    }
}

// The far end can be thousands of frames away, so the strip moves on at the edges.
void FrameStrip::scrollOn() {
    if (!drag_ || !scroller_) {
        return;
    }
    const StripPlace strip = place();
    const double by = strip.scrollSpeed(drag_->x) * std::chrono::duration<double>(ScrollStep).count();
    if (by != 0) {
        scroller_.ChangeView(strip.scrolled + by, nullptr, nullptr, true);
        drag(drag_->x);
    }
}

bool FrameStrip::moveEnd(int by) {
    const std::optional<TrimEnd> end = focusedEnd();
    if (!end) {
        return false;
    }
    const std::size_t now = frameAt(*end);
    if (by > 0 || now > 0) {
        change_([&] { model_.dragTrim(*end, now + static_cast<std::size_t>(by)); });
    }
    return true;
}

bool FrameStrip::dropEnd(bool counts) {
    const bool wasDragged = std::exchange(drag_, std::nullopt).has_value();
    scrollTimer_.Stop();
    if (!wasDragged && !model_.isTrimming()) {
        return false;
    }
    change_([&] { model_.endTrim(counts); });
    return true;
}

void FrameStrip::settle() {
    if (!drag_ && model_.isTrimming()) {
        dropEnd(true);
    }
}

}  // namespace snip::recorder::editor
