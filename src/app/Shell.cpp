#include "app/Shell.h"

#include "core/FileNames.h"
#include "core/StartOrder.h"
#include "text/Text.h"
#include "win/Com.h"
#include "win/Registry.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <memory>
#include <utility>

namespace snip::app {

namespace {

// Never seen by anyone, so it doesn't change with the name of the app.
constexpr wchar_t ValueName[] = L"Snipping";

struct TaskFreer {
    void operator()(wchar_t* words) const noexcept { CoTaskMemFree(words); }
};
using TaskString = std::unique_ptr<wchar_t, TaskFreer>;

std::wstring knownFolder(const KNOWNFOLDERID& which) {
    wchar_t* path = nullptr;
    // Also if it isn't there, as Screenshots before the first one.
    const HRESULT result = SHGetKnownFolderPath(which, KF_FLAG_DONT_VERIFY, nullptr, &path);
    const TaskString owned(path);
    require(result, "SHGetKnownFolderPath");
    return path;
}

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

std::wstring commandLine(const std::wstring& words) {
    return L"\"" + ownPath() + L"\" " + words;
}

}  // namespace

std::optional<std::wstring> pickFolder(HWND owner) {
    ComPtr<IFileOpenDialog> dialog;
    require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)), "FileOpenDialog");
    FILEOPENDIALOGOPTIONS options{};
    require(dialog->GetOptions(&options), "the options of the folder window");
    require(dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST),
            "the options of the folder window");
    if (FAILED(dialog->Show(owner))) {
        return std::nullopt;  // mostly because it was canceled
    }
    ComPtr<IShellItem> picked;
    require(dialog->GetResult(&picked), "the chosen folder");
    wchar_t* path = nullptr;
    const HRESULT result = picked->GetDisplayName(SIGDN_FILESYSPATH, &path);
    const TaskString owned(path);
    require(result, "the path of the chosen folder");
    return path;
}

void openFolder(const std::wstring& path) {
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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

void dragOut(const std::wstring& path) {
    ComPtr<IShellItem> file;
    ComPtr<IDataObject> data;
    require(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&file)), "the file to drag");
    require(file->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data)), "the file to drag");
    DWORD effect = 0;
    // Only ever a copy, because the clipboard still names this file.
    (void)SHDoDragDrop(nullptr, data.Get(), nullptr, DROPEFFECT_COPY, &effect);
}

std::wstring ownFolder() {
    return knownFolder(FOLDERID_LocalAppData) + L"\\Snipping";
}

Folder screenshotsFolder() {
    const std::wstring path = knownFolder(FOLDERID_Screenshots);
    return {.path = path, .name = folderName(path)};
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
    const std::wstring line = commandLine(QuietWord);
    requireSuccess(RegSetKeyValueW(HKEY_CURRENT_USER, run_.c_str(), ValueName, REG_SZ, line.c_str(),
                                   static_cast<DWORD>((line.size() + 1) * sizeof(wchar_t))),
                   "starting at sign-in");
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
        const auto set = [](const std::wstring& where, const wchar_t* name, const std::wstring& value) {
            requireSuccess(RegSetKeyValueW(HKEY_CURRENT_USER, where.c_str(), name, REG_SZ, value.c_str(),
                                           static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))),
                           "the menu of File Explorer");
        };
        set(key, L"MUIVerb", std::wstring(text(Text::SaveSnipsHere)));
        set(key, L"Icon", L"\"" + ownPath() + L"\",0");
        set(key, L"MultiSelectModel", L"Single");  // snips go into one folder
        set(key + L"\\command", nullptr, commandLine(FolderWord + std::wstring(L" \"%V\"")));
    }
}

OnlyOne::OnlyOne(const std::wstring& name) : mutex_(CreateMutexW(nullptr, FALSE, (L"Local\\" + name).c_str())) {
    // It is gone with the process, also after a crash.
    isFirst_ = mutex_ && GetLastError() != ERROR_ALREADY_EXISTS;
}

}  // namespace snip::app
