// The program as separate processes: one app, one settings window, and what they do when they are
// started again. Nothing reaches the screen, and all places are this test's own.
//
// The test starts itself for the others, with the name of its places before the usual words.

#include "Check.h"
#include "app/Program.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "settings/SettingsStore.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::app;
using link::Link;
using link::Role;
namespace fs = std::filesystem;

namespace {

Setup setupFor(const std::wstring& name) {
    const fs::path folder = fs::temp_directory_path() / name;
    return {.places = {.ownFolder = (folder / L"own").wstring(),
                       .registry = L"Software\\" + name,
                       .usualFolder = {.path = (folder / L"Screenshots").wstring(), .name = L"Screenshots"},
                       .apart = name,
                       .isTest = true},
            .signIn = L"Software\\" + name + L"\\SignIn",
            .classes = L"Software\\" + name + L"\\Classes",
            .startSelf = [name](const std::wstring& words) { return startSelf(name + L" " + words); }};
}

// Whatever this test starts ends with it, also if it fails.
void endAllWithThis() {
    // Never closed here, because closing it would also end this test, before it can say how it
    // went. Windows closes it after the test has ended.
    HANDLE const job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    CHECK(SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits));
    CHECK(AssignProcessToJobObject(job, GetCurrentProcess()));
}

template <typename Holds>
bool waitFor(Holds holds) {
    for (const ULONGLONG end = GetTickCount64() + 10000; !holds(); Sleep(5)) {
        if (GetTickCount64() > end) {
            return false;
        }
    }
    return true;
}

bool endsWell(const Handle& process) {
    DWORD code = 1;
    return process && WaitForSingleObject(process.get(), 10000) == WAIT_OBJECT_0 &&
           GetExitCodeProcess(process.get(), &code) && code == 0;
}

DWORD processOf(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process;
}

// The settings window of that process.
HWND settingsWindowOf(DWORD process) {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingControls", nullptr)) != nullptr;) {
        if (processOf(window) == process && IsWindowVisible(window)) {
            return window;
        }
    }
    return nullptr;
}

void runsOnce(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const auto start = std::chrono::steady_clock::now();
    const Handle app = setup.startSelf(QuietWord);
    CHECK(waitFor([&] { return Link::find(Role::App, name) != nullptr; }));
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    std::printf("app started in %.0f ms\n", took.count());
    HWND const there = Link::find(Role::App, name);

    CHECK(endsWell(setup.startSelf(QuietWord)));
    CHECK(Link::find(Role::App, name) == there && !Link::find(Role::Settings, name));

    // By hand it opens the settings, and the second time the same ones.
    CHECK(endsWell(setup.startSelf(L"")));
    CHECK(waitFor([&] { return Link::find(Role::Settings, name) != nullptr; }));
    const DWORD settings = processOf(Link::find(Role::Settings, name));
    CHECK(settings != processOf(there));
    CHECK(waitFor([&] { return settingsWindowOf(settings) != nullptr; }));
    CHECK(endsWell(setup.startSelf(L"")) && endsWell(setup.startSelf(SettingsWord)));
    CHECK(processOf(Link::find(Role::Settings, name)) == settings);

    // Closing it ends its process and leaves the app alone.
    const Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, settings));
    PostMessageW(settingsWindowOf(settings), WM_CLOSE, 0, 0);
    CHECK(endsWell(process) && !Link::find(Role::Settings, name));
    CHECK(WaitForSingleObject(app.get(), 0) == WAIT_TIMEOUT);

    CHECK(Session::end(name));
    CHECK(endsWell(app) && !Link::find(Role::App, name) && !Session::end(name));
}

void opensItsSettingsAtTheFirstStart(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    // Two at the same moment, as after an impatient second double click
    const Handle first = setup.startSelf(L"");
    const Handle second = setup.startSelf(L"");
    CHECK(waitFor([&] { return Link::find(Role::Settings, name) != nullptr; }));
    CHECK(waitFor([&] {
        return (WaitForSingleObject(first.get(), 0) == WAIT_OBJECT_0) != (WaitForSingleObject(second.get(), 0) == WAIT_OBJECT_0);
    }));
    const DWORD settings = processOf(Link::find(Role::Settings, name));
    CHECK(waitFor([&] { return settingsWindowOf(settings) != nullptr; }));
    const Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, settings));
    PostMessageW(settingsWindowOf(settings), WM_CLOSE, 0, 0);
    CHECK(endsWell(process));
    CHECK(Session::end(name));
    CHECK(endsWell(first) && endsWell(second));
}

void startsAtSignIn(const Setup& setup) {
    const SignIn signIn(setup.signIn);
    CHECK(!signIn.isOn());
    signIn.set(true);
    CHECK(signIn.isOn());
    wchar_t line[1024]{};
    DWORD size = sizeof line;
    const std::wstring run = setup.signIn + L"\\Run";
    CHECK(RegGetValueW(HKEY_CURRENT_USER, run.c_str(), L"Snipping", RRF_RT_REG_SZ, nullptr, line, &size) == ERROR_SUCCESS);
    CHECK(line[0] == L'"' && std::wstring(line).ends_with(L"ProgramTests.exe\" --quiet"));

    // Switched off in Task Manager, and on again here
    const std::wstring approved = setup.signIn + L"\\Explorer\\StartupApproved\\Run";
    const BYTE off[12] = {3};
    RegSetKeyValueW(HKEY_CURRENT_USER, approved.c_str(), L"Snipping", REG_BINARY, off, sizeof off);
    CHECK(!signIn.isOn());
    signIn.set(true);
    CHECK(signIn.isOn());
    signIn.set(false);
    CHECK(!signIn.isOn());
}

std::wstring readWords(const std::wstring& place, const wchar_t* name) {
    wchar_t words[1024]{};
    DWORD size = sizeof words;
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, place.c_str(), name, RRF_RT_REG_SZ, nullptr, words, &size);
    return status == ERROR_SUCCESS ? words : L"";
}

void savesWhereFileExplorerSays(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const SettingsStore store(setup.places.registry);
    // The app isn't running, so this starts it.
    const Handle app = setup.startSelf(L"--save-here \"C:\\\"");
    CHECK(waitFor([&] { return store.loadFolders().chosen == L"C:\\"; }));
    // It is running, so this only tells it.
    CHECK(endsWell(setup.startSelf(L"--save-here \"C:\\Windows\"")));
    CHECK(waitFor([&] { return store.loadFolders().chosen == L"C:\\Windows"; }));
    CHECK(!Link::find(Role::Settings, name));

    for (const wchar_t* const kind : {L"Directory", L"Directory\\Background", L"Drive"}) {
        const std::wstring entry = setup.classes + L"\\" + kind + L"\\shell\\SnippingSaveHere";
        CHECK(readWords(entry, L"MUIVerb") == L"Save snips here");
        CHECK(readWords(entry + L"\\command", nullptr).ends_with(L"ProgramTests.exe\" --save-here \"%V\""));
    }
    Settings off;
    off.explorerMenu = false;
    store.save(off, {});
    CHECK(waitFor([&] { return readWords(setup.classes + L"\\Drive\\shell\\SnippingSaveHere", L"MUIVerb").empty(); }));
    store.save({}, off);
    CHECK(Session::end(name) && endsWell(app));
}

void tellsWhenThePersonIsAway(const std::wstring& name) {
    std::vector<bool> heard;
    int endings = 0;
    const Session session({.away = [&](bool away) { heard.push_back(away); }, .ending = [&] { ++endings; }}, name + L"away");
    if (isLocked()) {
        CHECK(heard == std::vector{true});
        SendMessageW(session.window(), WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
    }
    heard.clear();
    const auto send = [&](UINT message, WPARAM what) { SendMessageW(session.window(), message, what, 0); };
    send(WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK);
    send(WM_POWERBROADCAST, PBT_APMSUSPEND);
    send(WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC);
    send(WM_POWERBROADCAST, PBT_APMRESUMESUSPEND);
    CHECK(heard == std::vector{true});  // awake, but still locked
    send(WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK);
    CHECK((heard == std::vector{true, false}));
    CHECK(SendMessageW(session.window(), WM_QUERYENDSESSION, 0, 0) == TRUE);
    send(WM_ENDSESSION, FALSE);  // someone else said no
    CHECK(endings == 0);
    send(WM_ENDSESSION, TRUE);
    CHECK(endings == 1);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1) {
        const std::vector<std::wstring> words(argv + 2, argv + argc);
        return run(readStartOrder(words), setupFor(argv[1]));
    }
    endAllWithThis();
    const std::wstring name = L"SnippingTest" + std::to_wstring(GetCurrentProcessId()) + L"Program";
    const Setup setup = setupFor(name);
    fs::create_directories(fs::temp_directory_path() / name);
    startsAtSignIn(setup);
    tellsWhenThePersonIsAway(name);
    runsOnce(setup);
    opensItsSettingsAtTheFirstStart(setup);
    savesWhereFileExplorerSays(setup);
    std::error_code ignored;
    fs::remove_all(fs::temp_directory_path() / name, ignored);
    RegDeleteTreeW(HKEY_CURRENT_USER, setup.places.registry.c_str());
    return snip::test::checkResult();
}
