#include "app/Giving.h"

#include "app/GivingLife.h"
#include "app/Shell.h"
#include "core/FileNames.h"
#include "files/Disk.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "settings/SettingsStore.h"
#include "text/Text.h"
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

// Whatever thread something happens on, the window hears of it.
constexpr UINT Opened = WM_APP;  // `wide` is what SHOpenWithDialog() said
constexpr UINT Asked = WM_APP + 1;
constexpr UINT TargetChosen = WM_APP + 2;
constexpr UINT Shared = WM_APP + 3;  // `wide` is whether another app got it

Rect rectOf(const RECT& area) { return {area.left, area.top, area.right, area.bottom}; }

bool isOnTop(HWND window) { return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

// What only Windows can do. When and for how long is decided by GivingLife.
class Giving {
public:
    explicit Giving(const StartOrder::Give& what)
        : what_(what), about_(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(what.window))), before_(GetForegroundWindow()), life_(what.to, now()) {
        HMONITOR const screen = MonitorFromWindow(about_, MONITOR_DEFAULTTOPRIMARY);
        isAbove_ = isOnTop(about_);
        std::optional<Rect> place;
        if (RECT area{}; !isAbove_ && IsWindowVisible(about_) && !IsIconic(about_) && GetWindowRect(about_, &area)) {
            place = rectOf(area);
        } else {
            about_ = nullptr;  // a card or a pin is nothing that another window could belong to, and may be gone by now
        }
        MONITORINFO its{.cbSize = sizeof(MONITORINFO)};
        GetMonitorInfoW(screen, &its);
        window_ = makeClearWindow(GivingClass, std::wstring(text(Text::AppName)).c_str(), windowProcOf<Giving, &Giving::handle>, this,
                                  roomForSharing(place, rectOf(its.rcWork), dpiOf(screen)), isAbove_);
    }

    ~Giving() { DestroyWindow(window_); }
    Giving(const Giving&) = delete;
    Giving& operator=(const Giving&) = delete;

    int run() {
        try {
            require(files::stampOf(what_.file) != 0 ? S_OK : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "the picture to give");
            what_.to == To::Share ? share() : what_.to == To::Print ? print() : openWith();
        } catch (...) {
            life_.couldNotStart();
        }
        SetTimer(window_, 1, static_cast<UINT>(std::chrono::duration_cast<std::chrono::milliseconds>(GivingLife::LookEvery).count()), nullptr);
        MSG message{};
        while (!life_.isOver() && GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        ShowWindow(window_, SW_HIDE);
        if (life_.hasToTell()) {
            const Text what = what_.to == To::Share ? Text::CouldNotShare : what_.to == To::Print ? Text::CouldNotPrint : Text::CouldNotOpenWith;
            MessageBoxW(IsWindow(about_) ? about_ : nullptr, std::wstring(text(what)).c_str(), std::wstring(text(Text::AppName)).c_str(),
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | (isAbove_ ? MB_TOPMOST : 0));
        }
        return life_.hasFailed() ? 1 : 0;
    }

private:
    void comeForward() {
        ShowWindow(window_, SW_SHOW);
        takeForeground(window_);
    }

    void share() {
        require(sharing::DataTransferManager::IsSupported() ? S_OK : E_NOTIMPL, "sharing");
        comeForward();
        const auto windows = winrt::get_activation_factory<sharing::DataTransferManager, IDataTransferManagerInterop>();
        winrt::check_hresult(windows->GetForWindow(window_, winrt::guid_of<sharing::DataTransferManager>(), winrt::put_abi(manager_)));
        const auto tell = [window = window_](UINT what, bool isSo = false) { PostMessageW(window, what, isSo, 0); };
        manager_.TargetApplicationChosen([tell](const auto&, const auto&) { tell(TargetChosen); });
        manager_.DataRequested([tell, file = what_.file](const auto&, const sharing::DataRequestedEventArgs& asked) {
            tell(Asked);
            const auto data = asked.Request().Data();
            try {
                data.ShareCompleted([tell](const auto&, const auto&) { tell(Shared, true); });
                data.ShareCanceled([tell](const auto&, const auto&) { tell(Shared, false); });
            } catch (const winrt::hresult_error&) {
                // An older Windows doesn't tell. Then this process just stays for a while.
            }
            fill(asked.Request(), file);
        });
        winrt::check_hresult(windows->ShowShareUIForWindow(window_));
    }

    static winrt::fire_and_forget fill(sharing::DataRequest request, std::wstring path) {
        const auto wait = request.GetDeferral();
        const auto data = request.Data();
        data.Properties().Title(stemOf(path));
        try {
            const auto file = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path);
            data.SetStorageItems({file});
            if (formatOf(path) != PictureFormat::Gif) {  // as a picture it wouldn't move
                data.SetBitmap(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromFile(file));
            }
        } catch (const winrt::hresult_error&) {
            request.FailWithDisplayText(text(Text::CouldNotShare));
        }
        wait.Complete();
    }

    void print() const {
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
        if (!ShellExecuteExW(&how) && GetLastError() != ERROR_CANCELLED) {
            throwLastError("printing");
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
            PostMessageW(window, Opened, static_cast<WPARAM>(static_cast<ULONG>(result)), 0);
            if (SUCCEEDED(com)) {
                CoUninitialize();
            }
        }).detach();
    }

    LRESULT handle(UINT message, WPARAM wide, LPARAM data) {
        switch (message) {
            case WM_TIMER: look(); return 0;
            case Asked: life_.askedForPicture(); return 0;
            case TargetChosen: life_.targetChosen(); return 0;
            case Shared:
                giveBack();
                life_.shared(wide != 0, now());
                return 0;
            case Opened: {
                using Answer = GivingLife::Answer;
                const auto result = static_cast<HRESULT>(static_cast<ULONG>(wide));
                giveBack();
                life_.openedWith(SUCCEEDED(result) ? Answer::Chosen : result == HRESULT_FROM_WIN32(ERROR_CANCELLED) ? Answer::Canceled : Answer::Failed, now());
                return 0;
            }
            case WM_CLOSE:
                life_.endWanted();
                cancelDialogs();  // the one that says what went wrong
                return 0;
            default: return DefWindowProcW(window_, message, wide, data);
        }
    }

    void look() {
        HWND const front = GetForegroundWindow();
        wchar_t kind[40]{};
        GetClassNameW(front, kind, static_cast<int>(std::size(kind)));
        const std::vector<HWND> others = what_.to == To::Print ? othersOfOurs() : std::vector<HWND>{};
        const auto todo = life_.look({.isClearInFront = front == window_,
                                      .isSharingInFront = std::wstring_view(kind) == L"Windows.UI.Core.CoreWindow",
                                      .others = others.size()},
                                     now());
        if (todo.givesKeysBack) {
            giveBack();
        }
        if (todo.comesForward) {
            takeForeground(others.front());
        }
        if (isAbove_) {
            raise(others, GetForegroundWindow());
        }
    }

    // The window that was used before gets the keys again, unless the person has gone on elsewhere.
    void giveBack() {
        HWND const next = IsWindow(about_) ? about_ : IsWindowVisible(before_) ? before_ : nullptr;
        if (GetForegroundWindow() == window_ && next) {
            SetForegroundWindow(next);
        }
        ShowWindow(window_, SW_HIDE);  // without one that could have them, Windows takes the next that is seen
    }

    // Above a pin as long as one of them is used. After that right below the window that is used instead, like any other.
    static void raise(const std::vector<HWND>& windows, HWND front) {
        const bool isInFront = std::ranges::find(windows, front) != windows.end();
        for (HWND const each : windows | std::views::reverse) {  // the one in front last, since each goes above all others
            if (isOnTop(each) != isInFront) {
                HWND const below = front && !isOnTop(front) ? front : HWND_NOTOPMOST;
                SetWindowPos(each, isInFront ? HWND_TOPMOST : below, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }

    // "Print Pictures" and what it opens belong to this process.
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
    bool isAbove_ = false;
    HWND window_ = nullptr;
    GivingLife life_;
    sharing::DataTransferManager manager_{nullptr};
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
