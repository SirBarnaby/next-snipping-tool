#include "recorder/editor/window/OpeningWindow.h"

#include "recorder/RecordingFiles.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/Places.h"
#include "text/Text.h"

#include <objbase.h>

#include <algorithm>
#include <utility>

namespace snip::recorder::editor {
namespace {

using namespace std::chrono_literals;

// Most GIFs are there before anybody could read this.
constexpr auto BeforeWords = 1s;

// The picture lies where the editor shows it, see Markup.h, so that it doesn't jump.
constexpr wchar_t OpeningMarkup[] = LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.RowDefinitions>
    <RowDefinition Height="48"/>
    <RowDefinition Height="*"/>
    <RowDefinition Height="180"/>
  </Grid.RowDefinitions>
  <Grid Grid.Row="1" Background="{ThemeResource SystemControlBackgroundChromeMediumLowBrush}">
    <Canvas x:Name="Room" Margin="16">
      <Image x:Name="First" Stretch="Fill" AutomationProperties.AccessibilityView="Raw"/>
    </Canvas>
    <Border x:Name="Progress" Margin="12" Padding="12,6" BorderThickness="1" VerticalAlignment="Bottom" HorizontalAlignment="Right"
            Background="{ThemeResource SystemControlBackgroundChromeMediumBrush}"
            BorderBrush="{ThemeResource SystemControlForegroundChromeHighBrush}" Visibility="Collapsed">
      <StackPanel Orientation="Horizontal">
        <ProgressRing x:Name="Ring" Width="16" Height="16" Margin="0,0,8,0"/>
        <TextBlock x:Name="Words" AutomationProperties.LiveSetting="Polite"/>
      </StackPanel>
    </Border>
  </Grid>
</Grid>)";

}  // namespace

OpeningWindow::OpeningWindow(const controls::ControlsWindow::Options& options, std::filesystem::path gif,
                             const std::filesystem::path& folder)
    : gif_(std::move(gif)),
      folder_(folder),
      window_(std::make_unique<controls::ControlsWindow>(options)),
      content_(xaml::Markup::XamlReader::Load(OpeningMarkup).as<xaml::Controls::Grid>()),
      changed_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!changed_) {
        throwLastError("opening a GIF");
    }
    // The strip below the picture is higher with larger text, see FrameStrip.
    constexpr double WithoutTimes = 160;
    constexpr double Times = 20;
    content_.RowDefinitions().GetAt(2).Height(xaml::GridLengthHelper::FromPixels(WithoutTimes + Times * window_->look().textPercent / 100));
    window_->setContent(content_);
    window_->onEvent(changed_.get(), [this] { showFirst(); });
    window_->onClosing([this] { return !wantedAgain_.isSinceThisMessage(); });
    part<xaml::Controls::Canvas>(content_, L"Room").SizeChanged([this](const auto&, const auto&) { place(); });
    reader_ = std::jthread([this](const std::stop_token& stop) { read(stop); });
}

OpeningWindow::~OpeningWindow() = default;

std::optional<GifClip> OpeningWindow::run() {
    window_->show();
    const auto began = std::chrono::steady_clock::now();
    bool hasSpoken = false;
    for (;;) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(began + BeforeWords - std::chrono::steady_clock::now());
        if (!hasSpoken && left <= 0ms) {
            hasSpoken = true;
            say(std::wstring(text(Text::OpeningGif)), true);
        }
        if (!window_->step(hasSpoken ? INFINITE : static_cast<DWORD>(left.count()))) {
            return std::nullopt;
        }
        std::exception_ptr failure;
        {
            const std::scoped_lock lock(mutex_);
            if (clip_) {
                return std::exchange(clip_, std::nullopt);
            }
            failure = std::exchange(failure_, nullptr);
        }
        if (failure) {
            hasSpoken = true;
            const ProblemWords problem = problemWords(Text::CouldNotOpenGif, knownFailure(failure));
            say(problem.what + L" " + problem.why, false);
        }
    }
}

bool OpeningWindow::bringForward() {
    if (!window_ || !window_->window()) {
        return false;
    }
    window_->bringForward();
    wantedAgain_.note();
    return true;
}

std::unique_ptr<controls::ControlsWindow> OpeningWindow::handOver() {
    window_->onEvent(nullptr, {});
    window_->onClosing({});
    return std::move(window_);
}

void OpeningWindow::read(const std::stop_token& stop) {
    const bool canRead = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    try {
        auto clip = clipOf(gif_, std::make_unique<FileBlocks>(folder_), [this](const Image& first) {
            {
                const std::scoped_lock lock(mutex_);
                first_ = std::make_shared<const Image>(first);
            }
            SetEvent(changed_.get());
        }, stop);
        const std::scoped_lock lock(mutex_);
        clip_ = std::move(clip);
    } catch (...) {  // the window says so
        const std::scoped_lock lock(mutex_);
        failure_ = std::current_exception();
    }
    SetEvent(changed_.get());
    if (canRead) {
        CoUninitialize();
    }
}

void OpeningWindow::showFirst() {
    std::shared_ptr<const Image> first;
    {
        const std::scoped_lock lock(mutex_);
        first = std::exchange(first_, nullptr);
    }
    if (first) {
        controls::copyInto(bitmap_, *first);
        part<xaml::Controls::Image>(content_, L"First").Source(bitmap_);
        place();
    }
}

void OpeningWindow::place() {
    const auto room = part<xaml::Controls::Canvas>(content_, L"Room");
    if (!bitmap_ || room.ActualWidth() <= 0 || !room.XamlRoot()) {
        return;
    }
    const View all{.crop = {.right = static_cast<std::uint32_t>(bitmap_.PixelWidth()), .bottom = static_cast<std::uint32_t>(bitmap_.PixelHeight())}};
    const Box box = PicturePlace(all, room.ActualWidth(), room.ActualHeight(), 1 / room.XamlRoot().RasterizationScale()).box();
    controls::place(part<xaml::Controls::Image>(content_, L"First"), box.left, box.top, box.width, box.height);
}

void OpeningWindow::say(const std::wstring& words, bool isBusy) {
    const auto ring = part<xaml::Controls::ProgressRing>(content_, L"Ring");
    ring.IsActive(isBusy);
    ring.Visibility(visibleIf(isBusy));
    const auto block = part<xaml::Controls::TextBlock>(content_, L"Words");
    block.Text(words);
    part<xaml::UIElement>(content_, L"Progress").Visibility(xaml::Visibility::Visible);
    controls::announce(block, words);
}

}  // namespace snip::recorder::editor
