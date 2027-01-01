#include "app/Giving.h"

#include "app/Shell.h"
#include "core/FileNames.h"
#include "files/Disk.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "settings/SettingsStore.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/ClearWindow.h"
#include "win/Clock.h"
#include "win/Com.h"
#include "win/Dpi.h"

#include <windows.h>

#include <unknwn.h>

#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace snip::app {

namespace {

namespace sharing = winrt::Windows::ApplicationModel::DataTransfer;
using To = StartOrder::Give::To;
using namespace std::chrono_literals;

// The room that Windows' window for sharing gets, at 100%. It lies in the middle of its owner and is never larger.
constexpr SIZE ShareRoom{600, 640};

// Windows' window comes after less than a second. If it doesn't, something is wrong with it.
constexpr Time LongestUntilAsked = 15s;
// Someone may still choose where to send it, but not all day.
constexpr Time LongestShare = 30min;
// What Windows does after its window has gone, such as printing, or starting the app that was chosen, is done here too.
constexpr Time Afterwards = 60s;
constexpr UINT LookMs = 100;
constexpr int LooksUntilGone = 10;

constexpr UINT Chosen = WM_APP;      // `wide` is what SHOpenWithDialog() said
constexpr UINT Shared = WM_APP + 1;  // `wide` is whether another app got it
constexpr UINT TargetChosen = WM_APP + 2;

class Giving {
public:
    explicit Giving(const StartOrder::Give& what)
        : what_(what), about_(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(what.window))), before_(GetForegroundWindow()), began_(now()) {
        isAbove_ = (GetWindowLongPtrW(about_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        if (isAbove_ || !IsWindowVisible(about_) || IsIconic(about_)) {
            // A card or a pin is nothing that another window could belong to, and may be gone by now.
            screen_ = MonitorFromWindow(about_, MONITOR_DEFAULTTOPRIMARY);
            about_ = nullptr;
        }
        makeWindow();
    }

    ~Giving() { DestroyWindow(window_); }
    Giving(const Giving&) = delete;
    Giving& operator=(const Giving&) = delete;

    int run() {
        try {
            require(files::stampOf(what_.file) != 0 ? S_OK : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "the picture to give");
            switch (what_.to) {
                case To::Share: share(); break;
                case To::Print: print(); break;
                case To::OpenWith: openWith(); break;
            }
        } catch (...) {
            isOver_ = hasFailed_ = true;
        }
        SetTimer(window_, 1, LookMs, nullptr);
        MSG message{};
        while (!isOver_ && GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        ShowWindow(window_, SW_HIDE);
        if (hasFailed_ && !isEnding_) {
            const Text what = what_.to == To::Share ? Text::CouldNotShare : what_.to == To::Print ? Text::CouldNotPrint : Text::CouldNotOpenWith;
            MessageBoxW(IsWindow(about_) ? about_ : nullptr, std::wstring(text(what)).c_str(), std::wstring(text(Text::AppName)).c_str(),
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | (isAbove_ ? MB_TOPMOST : 0));
        }
        return hasFailed_ ? 1 : 0;
    }

private:
    // Windows' windows need one that is shown.
    void makeWindow() {
        MONITORINFO its{.cbSize = sizeof(MONITORINFO)};
        HMONITOR const screen = about_ ? MonitorFromWindow(about_, MONITOR_DEFAULTTONEAREST) : screen_;
        GetMonitorInfoW(screen, &its);
        RECT middle = its.rcWork;
        if (about_) {
            GetWindowRect(about_, &middle);
        }
        const unsigned dpi = dpiOf(screen);
        const int width = std::min<int>(look::scaled(ShareRoom.cx, dpi), its.rcWork.right - its.rcWork.left);
        const int height = std::min<int>(look::scaled(ShareRoom.cy, dpi), its.rcWork.bottom - its.rcWork.top);
        const int left = std::clamp<int>((middle.left + middle.right - width) / 2, its.rcWork.left, its.rcWork.right - width);
        const int top = std::clamp<int>((middle.top + middle.bottom - height) / 2, its.rcWork.top, its.rcWork.bottom - height);
        window_ = makeClearWindow(GivingClass, std::wstring(text(Text::AppName)).c_str(), windowProcOf<Giving, &Giving::handle>, this,
                                  {left, top, left + width, top + height}, isAbove_);
    }

    void comeForward() {
        ShowWindow(window_, SW_SHOW);
        takeForeground(window_);
    }

    void share() {
        if (!sharing::DataTransferManager::IsSupported()) {
            isOver_ = hasFailed_ = true;
            return;
        }
        comeForward();
        const auto windows = winrt::get_activation_factory<sharing::DataTransferManager, IDataTransferManagerInterop>();
        winrt::check_hresult(windows->GetForWindow(window_, winrt::guid_of<sharing::DataTransferManager>(), winrt::put_abi(manager_)));
        manager_.DataRequested([this](const auto&, const sharing::DataRequestedEventArgs& asked) { fill(asked.Request()); });
        manager_.TargetApplicationChosen([window = window_](const auto&, const auto&) { PostMessageW(window, TargetChosen, 0, 0); });
        winrt::check_hresult(windows->ShowShareUIForWindow(window_));
    }

    winrt::fire_and_forget fill(sharing::DataRequest request) {
        isAsked_ = true;
        const auto wait = request.GetDeferral();
        const auto data = request.Data();
        data.Properties().Title(stemOf(what_.file));
        try {
            // On whatever thread
            data.ShareCompleted([window = window_](const auto&, const auto&) { PostMessageW(window, Shared, TRUE, 0); });
            data.ShareCanceled([window = window_](const auto&, const auto&) { PostMessageW(window, Shared, FALSE, 0); });
        } catch (const winrt::hresult_error&) {
            // An older Windows doesn't tell. Then this process just stays for a while.
        }
        try {
            const auto file = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(what_.file);
            data.SetStorageItems({file});
            if (formatOf(what_.file) != PictureFormat::Gif) {  // as a picture it wouldn't move
                data.SetBitmap(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(file));
            }
        } catch (const winrt::hresult_error&) {
            request.FailWithDisplayText(text(Text::CouldNotShare));
        }
        wait.Complete();
    }

    // The window that was used before gets the keys again, unless the person has gone on elsewhere.
    void giveBack() {
        HWND const next = IsWindow(about_) ? about_ : IsWindowVisible(before_) ? before_ : nullptr;
        if (GetForegroundWindow() == window_ && next) {
            SetForegroundWindow(next);
        }
        ShowWindow(window_, SW_HIDE);  // without one that could have them, Windows takes the next that is seen
    }

    void print() {
        // An app that is the usual one for pictures can have a "print" of its own that prints without a question, as Paint
        // has. So Windows' own is asked for by its name.
        HKEY opened = nullptr;
        RegOpenKeyExW(HKEY_CLASSES_ROOT, L"SystemFileAssociations\\image", 0, KEY_READ, &opened);
        const Owned<HKEY, RegCloseKey> pictures(opened);
        SHELLEXECUTEINFOW how{};
        how.cbSize = sizeof how;
        how.fMask = SEE_MASK_FLAG_NO_UI | (pictures ? SEE_MASK_CLASSKEY : 0);
        how.lpVerb = L"print";
        how.lpFile = what_.file.c_str();
        how.hkeyClass = pictures.get();
        how.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&how)) {
            isOver_ = true;
            hasFailed_ = GetLastError() != ERROR_CANCELLED;
        }
    }

    void openWith() {
        HWND const owner = about_ ? about_ : window_;
        if (owner == window_) {
            comeForward();
        }
        // It waits until its window is closed.
        std::thread([file = what_.file, owner, window = window_] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            const OPENASINFO how{.pcszFile = file.c_str(), .pcszClass = nullptr, .oaifInFlags = OAIF_EXEC | OAIF_HIDE_REGISTRATION};
            const HRESULT result = SHOpenWithDialog(owner, &how);
            PostMessageW(window, Chosen, static_cast<WPARAM>(static_cast<ULONG>(result)), 0);
            if (SUCCEEDED(com)) {
                CoUninitialize();
            }
        }).detach();
    }

    LRESULT handle(UINT message, WPARAM wide, LPARAM data) {
        switch (message) {
            case WM_TIMER: look(); return 0;
            case Shared:
                giveBack();
                overAt_ = now() + (wide ? Afterwards : 0s);  // the other app may still be reading
                return 0;
            case Chosen: {
                const auto result = static_cast<HRESULT>(static_cast<ULONG>(wide));
                giveBack();
                overAt_ = now() + (SUCCEEDED(result) ? Afterwards : 0s);
                hasFailed_ = FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED);
                return 0;
            }
            case TargetChosen: isTargetChosen_ = true; return 0;
            case WM_CLOSE:  // setup wants all of us to end
                isOver_ = isEnding_ = true;
                cancelDialogs();  // the one that says what went wrong
                return 0;
            default: return DefWindowProcW(window_, message, wide, data);
        }
    }

    void look() {
        const Time time = now();
        if (overAt_) {
            isOver_ = time >= *overAt_;
        } else if (what_.to == To::Share) {
            lookAfterSharing(time);
        } else if (what_.to == To::Print) {
            lookAfterPrinting(time);
        }
    }

    void lookAfterSharing(Time time) {
        HWND const front = GetForegroundWindow();
        const bool isOurs = front == window_;
        wchar_t kind[40]{};
        GetClassNameW(front, kind, static_cast<int>(std::size(kind)));
        // Windows' window has come, and it takes the keys. Any other in front is one that the person uses meanwhile.
        hasCome_ = hasCome_ || std::wstring_view(kind) == L"Windows.UI.Core.CoreWindow";
        // Once it has gone, the keys are here again, where nobody could see what they do. Windows doesn't always tell
        // that it was closed: not if that was before it had asked for the picture.
        looksInFront_ = hasCome_ && isOurs ? looksInFront_ + 1 : 0;
        if (looksInFront_ >= LooksUntilGone) {
            giveBack();
            looksInFront_ = 0;
            if (!isTargetChosen_) {
                overAt_ = time + Afterwards;
                return;
            }
        }
        isOver_ = time - began_ > (isAsked_ || hasCome_ ? LongestShare : LongestUntilAsked);
        hasFailed_ = isOver_ && !isAsked_ && !hasCome_;
    }

    // "Print Pictures" and what it opens belong to this process, but it tells nobody when it is done.
    void lookAfterPrinting(Time time) {
        const std::vector<HWND> windows = othersOfOurs();
        if (!windows.empty()) {
            const bool isNew = std::exchange(isPrinting_, true) == false;
            seenAt_ = time;
            if (isNew) {
                takeForeground(windows.front());
            }
            if (isAbove_) {
                // Above a pin as long as it is used. After that right below the window that is used instead, like any other.
                // The one in front comes last when they are raised, since each goes above all others.
                HWND const front = GetForegroundWindow();
                const auto isOnTop = [](HWND each) { return (GetWindowLongPtrW(each, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; };
                const bool isInFront = std::ranges::find(windows, front) != windows.end();
                for (HWND const each : windows | std::views::reverse) {
                    if (isOnTop(each) != isInFront) {
                        SetWindowPos(each, isInFront ? HWND_TOPMOST : front && !isOnTop(front) ? front : HWND_NOTOPMOST, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
                }
            }
        }
        isOver_ = time - (isPrinting_ ? seenAt_ : began_) > Afterwards;
    }

    [[nodiscard]] std::vector<HWND> othersOfOurs() const {
        struct Search {
            HWND window;
            std::vector<HWND> found;
        } search{window_, {}};
        EnumWindows(
            [](HWND window, LPARAM data) -> BOOL {
                auto& search = *reinterpret_cast<Search*>(data);
                DWORD process = 0;
                GetWindowThreadProcessId(window, &process);
                if (process == GetCurrentProcessId() && window != search.window && IsWindowVisible(window)) {
                    search.found.push_back(window);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        return std::move(search.found);
    }

    StartOrder::Give what_;
    HWND about_;  // null if it is always on top, or gone
    HWND before_;
    HMONITOR screen_ = nullptr;
    bool isAbove_ = false;
    HWND window_ = nullptr;
    Time began_;
    std::optional<Time> overAt_;
    bool isOver_ = false;
    bool hasFailed_ = false;
    sharing::DataTransferManager manager_{nullptr};
    std::atomic<bool> isAsked_ = false;
    bool isPrinting_ = false;
    Time seenAt_{};
    bool isEnding_ = false;
    bool isTargetChosen_ = false;
    bool hasCome_ = false;
    int looksInFront_ = 0;
};

}  // namespace

int give(const StartOrder::Give& what) { return Giving(what).run(); }

void givePicture(const Setup& setup, To to, HWND window, const Image& picture, const std::wstring& stem) {
    std::wstring file = L"?";  // which no file can be called. Then the other process says that it didn't work
    try {
        const bool isForADay = SettingsStore(setup.places.registry).load().keepSnipsForADay;
        const files::Written copy = files::giveCopy(setup.places.ownFolder, stem + L".png", files::toPng(picture), isForADay ? files::Day : files::ShortestGiven,
                                                    setup.places.write);
        file = copy.error == ERROR_SUCCESS ? copy.path : file;
    } catch (const std::exception&) {
        // Too little memory
    }
    (void)setup.startSelf(wordsFor(StartOrder::Give{.to = to, .file = file, .window = reinterpret_cast<std::uintptr_t>(window)}));
}

}  // namespace snip::app
