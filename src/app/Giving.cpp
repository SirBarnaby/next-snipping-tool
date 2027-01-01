#include "app/Giving.h"

#include "app/Shell.h"
#include "core/FileNames.h"
#include "files/Disk.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/ClickThrough.h"
#include "win/Clock.h"
#include "win/Com.h"
#include "win/Dpi.h"
#include "win/HiddenWindow.h"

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
#include <optional>
#include <string>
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

constexpr UINT Chosen = WM_APP;      // `wide` is what SHOpenWithDialog() said
constexpr UINT Shared = WM_APP + 1;  // `wide` is whether another app got it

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
        if (hasFailed_) {
            const Text what = what_.to == To::Share ? Text::CouldNotShare : what_.to == To::Print ? Text::CouldNotPrint : Text::CouldNotOpenWith;
            MessageBoxW(about_, std::wstring(text(what)).c_str(), std::wstring(text(Text::AppName)).c_str(),
                        MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | (isAbove_ ? MB_TOPMOST : 0));
        }
        return hasFailed_ ? 1 : 0;
    }

private:
    // Nothing of it is to be seen, and the mouse goes through it. Windows' windows need one that is shown.
    void makeWindow() {
        WNDCLASSW kind{};
        kind.lpfnWndProc = windowProcOf<Giving, &Giving::handle>;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.lpszClassName = GivingClass;
        RegisterClassW(&kind);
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
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | (isAbove_ ? WS_EX_TOPMOST : 0), GivingClass,
                                  std::wstring(text(Text::AppName)).c_str(), WS_POPUP, left, top, width, height, nullptr, nullptr, kind.hInstance, nullptr);
        if (!window_) {
            throwLastError("the window for giving a picture");
        }
        letMouseThrough(window_, true);
        SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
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
        if (GetForegroundWindow() == window_) {
            SetForegroundWindow(about_ ? about_ : before_);
        }
        ShowWindow(window_, SW_HIDE);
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
            case WM_CLOSE: isOver_ = true; return 0;  // setup wants all of us to end
            default: return DefWindowProcW(window_, message, wide, data);
        }
    }

    void look() {
        const Time time = now();
        if (overAt_) {
            isOver_ = time >= *overAt_;
        } else if (what_.to == To::Share) {
            isOver_ = time - began_ > (isAsked_ ? LongestShare : LongestUntilAsked);
            hasFailed_ = isOver_ && !isAsked_;
        } else if (what_.to == To::Print) {
            lookAfterPrinting(time);
        }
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
            if (const bool isInFront = std::ranges::find(windows, GetForegroundWindow()) != windows.end(); isAbove_ && isInFront != isRaised_) {
                // Above a pin as long as it is used, and below it again like any other window after that.
                isRaised_ = isInFront;
                for (HWND const each : windows) {
                    SetWindowPos(each, isInFront ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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
    bool isRaised_ = false;
    Time seenAt_{};
};

}  // namespace

int give(const StartOrder::Give& what) { return Giving(what).run(); }

void givePicture(const Setup& setup, To to, HWND window, const Image& picture, const std::wstring& stem) {
    const std::wstring name = stem + L".png";
    files::Written copy;
    try {
        copy = files::giveCopy(setup.places.ownFolder, name, files::toPng(picture));
    } catch (const std::exception&) {
        copy.path.clear();  // too little memory
    }
    // Without the file the other process says that it couldn't.
    const std::wstring file = copy.path.empty() ? files::pathIn(files::pathIn(setup.places.ownFolder, files::GivenFolder), name) : copy.path;
    (void)setup.startSelf(wordsFor(StartOrder::Give{.to = to, .file = file, .window = reinterpret_cast<std::uintptr_t>(window)}));
}

}  // namespace snip::app
