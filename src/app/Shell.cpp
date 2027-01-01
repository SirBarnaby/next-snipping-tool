#include "app/Shell.h"

#include "core/StartOrder.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/Bitmap.h"
#include "win/ClearWindow.h"
#include "win/Com.h"
#include "win/Registry.h"

#include <exdisp.h>
#include <servprov.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

namespace snip::app {

std::wstring ownPath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) {
            throwLastError("GetModuleFileName");
        }
        if (length < path.size()) {
            path.resize(length);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

namespace {

// Never seen by anyone, so it doesn't change with the name of the app.
constexpr wchar_t ValueName[] = L"Snipping";

using TaskString = Owned<wchar_t*, CoTaskMemFree>;

std::wstring knownFolder(const KNOWNFOLDERID& which) {
    wchar_t* path = nullptr;
    // Also if it isn't there, as Screenshots before the first one.
    const HRESULT result = SHGetKnownFolderPath(which, KF_FLAG_DONT_VERIFY, nullptr, &path);
    const TaskString owned(path);
    require(result, "SHGetKnownFolderPath");
    return path;
}

std::wstring commandLine(const std::wstring& words) {
    return L"\"" + ownPath() + L"\" " + words;
}

std::optional<std::wstring> pickedIn(IFileDialog& dialog, FILEOPENDIALOGOPTIONS more, HWND owner) {
    FILEOPENDIALOGOPTIONS options{};
    require(dialog.GetOptions(&options), "the options of the window for files");
    require(dialog.SetOptions(options | more | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST), "the options of the window for files");
    if (FAILED(dialog.Show(owner))) {
        return std::nullopt;  // mostly because it was canceled
    }
    ComPtr<IShellItem> picked;
    require(dialog.GetResult(&picked), "what was chosen");
    wchar_t* path = nullptr;
    const HRESULT result = picked->GetDisplayName(SIGDN_FILESYSPATH, &path);
    const TaskString owned(path);
    require(result, "the path of what was chosen");
    return path;
}

}  // namespace

DialogOwner::DialogOwner() : before_(GetForegroundWindow()) {
    POINT at{};
    GetCursorPos(&at);
    MONITORINFO its{.cbSize = sizeof(MONITORINFO)};
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &its);
    window_ = makeClearWindow(L"SnippingOwner", std::wstring(text(Text::AppName)).c_str(), DefWindowProcW, nullptr,
                              {its.rcWork.left, its.rcWork.top, its.rcWork.right, its.rcWork.bottom}, true);
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    takeForeground(window_);
}

DialogOwner::~DialogOwner() {
    const bool wasInFront = isInFront();  // or the person has gone on elsewhere
    DestroyWindow(window_);
    if (wasInFront && before_) {
        SetForegroundWindow(before_);
    }
}

bool isInFront() noexcept {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

std::optional<std::wstring> pickFolder(HWND owner) {
    ComPtr<IFileOpenDialog> dialog;
    require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)), "FileOpenDialog");
    return pickedIn(*dialog.Get(), FOS_PICKFOLDERS, owner);
}

std::optional<std::wstring> pickPlace(HWND owner, std::span<const PictureFormat> formats, const std::wstring& folder, const std::wstring& name,
                                      bool alsoVideo) {
    ComPtr<IFileSaveDialog> dialog;
    require(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)), "FileSaveDialog");
    std::vector<COMDLG_FILTERSPEC> kinds;
    for (const PictureFormat format : formats) {
        switch (format) {  // text() is there for as long as the program
            case PictureFormat::Jpg: kinds.push_back({text(Text::JpgPicture).data(), L"*.jpg;*.jpeg"}); break;
            case PictureFormat::Gif: kinds.push_back({text(Text::GifPicture).data(), L"*.gif"}); break;
            default: kinds.push_back({text(Text::PngPicture).data(), L"*.png"}); break;
        }
    }
    if (alsoVideo) {
        kinds.push_back({text(Text::Mp4Video).data(), L"*.mp4"});
    }
    const PictureFormat first = formatOf(name).value_or(formats.front());
    const auto chosen = std::ranges::find(formats, first);
    require(dialog->SetFileTypes(static_cast<UINT>(kinds.size()), kinds.data()), "the kinds of files");
    require(dialog->SetFileTypeIndex(chosen == formats.end() ? 1 : static_cast<UINT>(chosen - formats.begin()) + 1), "the kind of the file");
    // With one that is set, Windows changes the ending together with the kind.
    require(dialog->SetDefaultExtension(usualEnding(first).c_str() + 1), "the ending of the file");
    require(dialog->SetFileName(name.c_str()), "the name of the file");
    // Without that folder Windows begins where it did last time.
    if (ComPtr<IShellItem> place; SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&place)))) {
        require(dialog->SetFolder(place.Get()), "the folder to begin in");
    }
    return pickedIn(*dialog.Get(), FOS_OVERWRITEPROMPT | FOS_STRICTFILETYPES | FOS_NOREADONLYRETURN, owner);
}

std::optional<std::wstring> pickPicture(HWND owner, const std::wstring& folder) {
    ComPtr<IFileOpenDialog> dialog;
    require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)), "FileOpenDialog");
    // What can be saved again as it was
    const COMDLG_FILTERSPEC kinds[] = {{text(Text::PicturesToOpen).data(), L"*.png;*.jpg;*.jpeg;*.gif"}};
    require(dialog->SetFileTypes(static_cast<UINT>(std::size(kinds)), kinds), "the kinds of files");
    if (ComPtr<IShellItem> place; SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&place)))) {
        require(dialog->SetDefaultFolder(place.Get()), "the folder to begin in");
    }
    return pickedIn(*dialog.Get(), FOS_FILEMUSTEXIST, owner);
}

void takeForeground(HWND window) noexcept {
    if (SetForegroundWindow(window) && GetForegroundWindow() == window) {
        return;
    }
    // Windows lets whoever shares the input of the program in front. Not if that hangs, or we would too.
    HWND const front = GetForegroundWindow();
    const DWORD other = front && !IsHungAppWindow(front) ? GetWindowThreadProcessId(front, nullptr) : 0;
    if (other != 0 && other != GetCurrentThreadId() && AttachThreadInput(GetCurrentThreadId(), other, TRUE)) {
        SetForegroundWindow(window);
        AttachThreadInput(GetCurrentThreadId(), other, FALSE);
    }
}

void cancelDialogs() noexcept {
    EnumWindows(
        [](HWND window, LPARAM) -> BOOL {
            wchar_t kind[16]{};
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            GetClassNameW(window, kind, static_cast<int>(std::size(kind)));
            if (process == GetCurrentProcessId() && std::wstring_view(kind) == L"#32770") {
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
            return TRUE;
        },
        0);
}

void openFolder(const std::wstring& path) {
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

std::optional<std::wstring> folderInExplorer() {
    // Windows lists them in the order in which they were opened, and the topmost one is meant.
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, L"CabinetWClass", nullptr)) != nullptr) {
        if (IsWindowVisible(window) && !IsIconic(window)) {
            break;
        }
    }
    ComPtr<IShellWindows> all;
    if (!window || FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all)))) {
        return std::nullopt;
    }
    long count = 0;
    all->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT which{};
        which.vt = VT_I4;
        which.lVal = i;
        ComPtr<IDispatch> item;
        ComPtr<IWebBrowserApp> browser;
        SHANDLE_PTR its = 0;
        if (all->Item(which, &item) != S_OK || !item || FAILED(item.As(&browser)) || FAILED(browser->get_HWND(&its)) ||
            reinterpret_cast<HWND>(its) != window) {
            continue;
        }
        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> shell;
        ComPtr<IShellView> view;
        ComPtr<IFolderView> folderView;
        ComPtr<IShellItem> folder;
        wchar_t* path = nullptr;
        if (SUCCEEDED(browser.As(&services)) && SUCCEEDED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&shell))) &&
            SUCCEEDED(shell->QueryActiveShellView(&view)) && SUCCEEDED(view.As(&folderView)) &&
            SUCCEEDED(folderView->GetFolder(IID_PPV_ARGS(&folder))) && SUCCEEDED(folder->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            const TaskString owned(path);
            return std::wstring(path);
        }
    }
    return std::nullopt;
}

bool recycle(const std::wstring& path) {
    const std::wstring list = path + L'\0';  // ends with two zeros, since it could be many files
    SHFILEOPSTRUCTW what{};
    what.wFunc = FO_DELETE;
    what.pFrom = list.c_str();
    what.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT;
    (void)SHFileOperationW(&what);
    // Someone may have said no, or have deleted it before. Only the file itself tells.
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
}

namespace {

// As with a file from File Explorer, whose own pictures stand above the pointer too. It is no reason to fail.
void hangOnPointer(IDataObject& data, const Image& shown) {
    const auto width = static_cast<int>(shown.width());
    const auto height = static_cast<int>(shown.height());
    ComPtr<IDragSourceHelper2> helper;
    if (shown.empty() || FAILED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper)))) {
        return;
    }
    Bitmap bitmap(width, height);
    if (!bitmap.handle) {
        return;
    }
    const Image picture = withEdge(shown, look::pin::GrayBorder.red);  // Windows itself multiplies its alpha in
    std::memcpy(bitmap.pixels, picture.pixels().data(), picture.pixels().size());
    (void)helper->SetFlags(DSH_ALLOWDROPDESCRIPTIONTEXT);  // "Copy to Documents" beside it
    SHDRAGIMAGE how{.sizeDragImage = {width, height}, .ptOffset = {width / 2, height}, .hbmpDragImage = bitmap.handle.get(), .crColorKey = CLR_NONE};
    if (SUCCEEDED(helper->InitializeFromBitmap(&how, &data))) {
        (void)bitmap.handle.release();  // it belongs to Windows now
    }
}

}  // namespace

void dragOut(const std::wstring& path, const Image& shown) {
    ComPtr<IShellItem> file;
    ComPtr<IDataObject> data;
    require(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&file)), "the file to drag");
    require(file->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data)), "the file to drag");
    hangOnPointer(*data.Get(), shown);
    DWORD effect = 0;
    // Only ever a copy, because the clipboard still names this file.
    (void)SHDoDragDrop(nullptr, data.Get(), nullptr, DROPEFFECT_COPY, &effect);
}

std::wstring ownFolder() {
    return knownFolder(FOLDERID_LocalAppData) + L"\\Snipping";
}

Folder screenshotsFolder() {
    return folderAt(knownFolder(FOLDERID_Screenshots));
}

Handle startSelf(const std::wstring& words) {
    std::wstring line = commandLine(words);
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(ownPath().c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &started)) {
        return nullptr;
    }
    CloseHandle(started.hThread);
    // It is started because someone clicked on us, so its window may come to the front.
    AllowSetForegroundWindow(started.dwProcessId);
    return Handle(started.hProcess);
}

bool isElevated() noexcept {
    HANDLE opened = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &opened)) {
        return false;
    }
    const Handle token(opened);
    TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
    DWORD size = 0;
    return GetTokenInformation(token.get(), TokenElevationType, &type, sizeof type, &size) && type == TokenElevationTypeFull;
}

bool startSelfByExplorer(const std::wstring& words) noexcept {
    // Windows' own way to it: the desktop belongs to File Explorer, and what that starts has its rights.
    ComPtr<IShellWindows> all;
    ComPtr<IDispatch> desktop;
    ComPtr<IServiceProvider> services;
    ComPtr<IShellBrowser> browser;
    ComPtr<IShellView> view;
    ComPtr<IDispatch> background;
    ComPtr<IShellFolderViewDual> folder;
    ComPtr<IDispatch> application;
    ComPtr<IShellDispatch2> shell;
    VARIANT none{};
    long window = 0;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&all))) ||
        all->FindWindowSW(&none, &none, SWC_DESKTOP, &window, SWFO_NEEDDISPATCH, &desktop) != S_OK || !desktop ||
        FAILED(desktop.As(&services)) || FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view)) || FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background))) ||
        FAILED(background.As(&folder)) || FAILED(folder->get_Application(&application)) || FAILED(application.As(&shell))) {
        return false;
    }
    const auto textOf = [](const std::wstring& text) {
        VARIANT value{};
        value.vt = VT_BSTR;
        value.bstrVal = SysAllocString(text.c_str());
        return value;
    };
    VARIANT given = textOf(words);
    BSTR const program = SysAllocString(ownPath().c_str());
    const HRESULT result = shell->ShellExecute(program, given, none, none, none);
    SysFreeString(program);
    VariantClear(&given);
    return SUCCEEDED(result);
}

SignIn::SignIn(std::wstring place)
    : run_(place + L"\\Run"), approved_(std::move(place) + L"\\Explorer\\StartupApproved\\Run") {}

bool SignIn::isOn() const {
    if (RegGetValueW(HKEY_CURRENT_USER, run_.c_str(), ValueName, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    // Task Manager leaves the entry and notes here that it is switched off. The first number is
    // odd then.
    BYTE noted[12]{};
    DWORD size = sizeof noted;
    return RegGetValueW(HKEY_CURRENT_USER, approved_.c_str(), ValueName, RRF_RT_REG_BINARY, nullptr, noted, &size) !=
               ERROR_SUCCESS ||
           noted[0] % 2 == 0;
}

void SignIn::set(bool on) const {
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, run_.c_str(), ValueName);
        return;
    }
    writeWords(HKEY_CURRENT_USER, run_.c_str(), ValueName, commandLine(QuietWord));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, approved_.c_str(), ValueName);
}

void SignIn::forget() const {
    set(false);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, approved_.c_str(), ValueName);
}

void ExplorerMenu::show(bool shown) const {
    // A folder, the empty part of an open one, and a drive
    for (const wchar_t* const kind : {L"Directory", L"Directory\\Background", L"Drive"}) {
        const std::wstring key = place_ + L"\\" + kind + L"\\shell\\SnippingSaveHere";
        if (!shown) {
            RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str());
            continue;
        }
        writeWords(HKEY_CURRENT_USER, key.c_str(), L"MUIVerb", std::wstring(text(Text::SaveSnipsHere)));
        writeWords(HKEY_CURRENT_USER, key.c_str(), L"Icon", L"\"" + ownPath() + L"\",0");
        writeWords(HKEY_CURRENT_USER, key.c_str(), L"MultiSelectModel", L"Single");  // snips go into one folder
        writeWords(HKEY_CURRENT_USER, (key + L"\\command").c_str(), nullptr,
                   commandLine(FolderWord + std::wstring(L" \"%V\"")));
    }
}

OnlyOne::OnlyOne(const std::wstring& name, const std::function<bool()>& hasTold) {
    // On a busy PC one that was killed has kept its place for longer than five seconds.
    constexpr DWORD LongestMs = 30000;
    for (const ULONGLONG end = GetTickCount64() + LongestMs;; Sleep(20)) {
        // It is gone with the process, also after a crash.
        mutex_.reset(CreateMutexW(nullptr, FALSE, (L"Local\\" + name).c_str()));
        isFirst_ = mutex_ && GetLastError() != ERROR_ALREADY_EXISTS;
        if (isFirst_) {
            return;
        }
        mutex_.reset();  // or this one would keep the place taken by itself
        if (!hasTold || hasTold() || GetTickCount64() >= end) {
            return;
        }
    }
}

}  // namespace snip::app
