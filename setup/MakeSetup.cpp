// Makes the setup file, a package for Windows' own installer.
//
//   MakeSetup <program.exe> <icon.ico> <setup.msi> <version>
//
// It installs for one person and never asks for an administrator. Installing, replacing another
// version, taking everything back after a fault and removing are all Windows' work. This only says
// what belongs where. What the app has to do itself, it does when it is started with words from
// core/StartOrder.h.

#include "core/StartOrder.h"
#include "text/Text.h"

#include <windows.h>

#include <objbase.h>
#undef PID_SECURITY  // means something else to the installer
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using snip::Text;
using snip::text;

namespace {

// Never to be changed. By the first one Windows knows that another file is a version of the same
// app, and by the second one what it has put in place.
constexpr wchar_t AllVersions[] = L"{085671C6-E17E-4B7E-94D8-431725108A4A}";
constexpr wchar_t ComponentId[] = L"{4CB8B553-3D96-4F98-8ECD-E2B864F6EF5A}";

constexpr wchar_t Program[] = L"Snipping.exe";  // on the disk, and in the tables
constexpr wchar_t AppId[] = L"Snipping.App";    // as in Main.cpp, so that its windows belong to its entry in Start
constexpr wchar_t Cabinet[] = L"app.cab";
constexpr wchar_t Component[] = L"App";
constexpr wchar_t AppFolder[] = L"AppFolder";

void check(UINT result, const std::wstring& what) {
    if (result != ERROR_SUCCESS) {
        throw std::runtime_error(fs::path(what).string() + " failed with " + std::to_string(result));
    }
}

struct Stream {
    fs::path file;
};
using Value = std::variant<std::monostate, int, std::wstring, Stream>;

class Package {
public:
    explicit Package(const fs::path& file) {
        check(MsiOpenDatabaseW(file.c_str(), MSIDBOPEN_CREATEDIRECT, &database_), L"making the file");
    }

    void makeTable(const std::wstring& name, const std::wstring& columns, const std::wstring& key) {
        execute(L"CREATE TABLE `" + name + L"` (" + columns + L" PRIMARY KEY " + key + L")", {});
    }
    // One value for each column of the table, in their order.
    void add(const std::wstring& table, const std::vector<Value>& row) {
        std::wstring marks;
        for (std::size_t i = 0; i < row.size(); ++i) {
            marks += i == 0 ? L"?" : L",?";
        }
        execute(L"INSERT INTO `" + table + L"` (" + columnsOf(table) + L") VALUES (" + marks + L")", row);
    }
    // What Windows reads before it opens the tables.
    void describe(const std::wstring& name, const std::wstring& code) {
        PMSIHANDLE summary;
        check(MsiGetSummaryInformationW(database_, nullptr, 9, &summary), L"the summary");
        const auto words = [&](UINT property, const std::wstring& value) {
            check(MsiSummaryInfoSetPropertyW(summary, property, VT_LPSTR, 0, nullptr, value.c_str()), L"the summary");
        };
        const auto number = [&](UINT property, UINT type, int value) {
            check(MsiSummaryInfoSetPropertyW(summary, property, type, value, nullptr, nullptr), L"the summary");
        };
        number(PID_CODEPAGE, VT_I2, 1252);
        words(PID_TITLE, name);
        words(PID_SUBJECT, name);
        words(PID_AUTHOR, name);
        words(PID_TEMPLATE, L"x64;1033");
        words(PID_REVNUMBER, code);
        number(PID_PAGECOUNT, VT_I4, 500);  // needs version 5.0 of the installer
        constexpr int Compressed = 2;
        constexpr int NoAdministrator = 8;
        number(PID_WORDCOUNT, VT_I4, Compressed | NoAdministrator);
        number(PID_SECURITY, VT_I4, 2);  // to be opened for reading only
        check(MsiSummaryInfoPersist(summary), L"the summary");
    }
    void finish() { check(MsiDatabaseCommit(database_), L"writing the file"); }

private:
    void execute(const std::wstring& words, const std::vector<Value>& values) {
        PMSIHANDLE view;
        check(MsiDatabaseOpenViewW(database_, words.c_str(), &view), words);
        PMSIHANDLE record = MsiCreateRecord(static_cast<UINT>(values.size()));
        for (UINT i = 0; i < values.size(); ++i) {
            const Value& value = values[i];
            if (const auto* const number = std::get_if<int>(&value)) {
                check(MsiRecordSetInteger(record, i + 1, *number), words);
            } else if (const auto* const string = std::get_if<std::wstring>(&value)) {
                check(MsiRecordSetStringW(record, i + 1, string->c_str()), words);
            } else if (const auto* const stream = std::get_if<Stream>(&value)) {
                check(MsiRecordSetStreamW(record, i + 1, stream->file.c_str()), words);
            }
        }
        check(MsiViewExecute(view, values.empty() ? MSIHANDLE{0} : MSIHANDLE{record}), words);
    }
    [[nodiscard]] std::wstring columnsOf(const std::wstring& table) {
        if (table == L"_Streams") {
            return L"`Name`,`Data`";
        }
        PMSIHANDLE view;
        PMSIHANDLE names;
        check(MsiDatabaseOpenViewW(database_, (L"SELECT * FROM `" + table + L"`").c_str(), &view), table);
        check(MsiViewGetColumnInfo(view, MSICOLINFO_NAMES, &names), table);
        std::wstring columns;
        for (UINT i = 1; i <= MsiRecordGetFieldCount(names); ++i) {
            wchar_t name[64]{};
            DWORD size = 64;
            check(MsiRecordGetStringW(names, i, name, &size), table);
            columns += (i == 1 ? L"`" : L",`") + std::wstring(name) + L"`";
        }
        return columns;
    }

    PMSIHANDLE database_;
};

std::wstring newId() {
    GUID id{};
    wchar_t words[40]{};
    if (FAILED(CoCreateGuid(&id)) || StringFromGUID2(id, words, 40) == 0) {
        throw std::runtime_error("no number for the package");
    }
    return words;
}

// Names in the tables have a short form for old programs, unless they are short themselves.
std::wstring named(const std::wstring& name) {
    std::wstring brief;
    for (const wchar_t letter : name) {
        if ((letter >= L'0' && letter <= L'9') || (letter >= L'A' && letter <= L'Z') || (letter >= L'a' && letter <= L'z')) {
            brief += letter;
        }
    }
    brief = brief.substr(0, 8);
    return brief == name ? name : brief + L"|" + name;
}

// Packed by the tool that comes with Windows.
void pack(const fs::path& program, const fs::path& cabinet) {
    std::wstring line = L"makecab.exe /V0 /D CompressionType=LZX /D CompressionMemory=21 \"" + program.wstring() + L"\" \"" +
                        cabinet.wstring() + L"\"";
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &how, &started)) {
        throw std::runtime_error("makecab doesn't start");
    }
    WaitForSingleObject(started.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(started.hProcess, &code);
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);
    check(code, L"makecab");
}

void makeTables(Package& package) {
    package.makeTable(L"Property", L"`Property` CHAR(72) NOT NULL, `Value` LONGCHAR NOT NULL LOCALIZABLE", L"`Property`");
    package.makeTable(L"Directory",
                      L"`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE",
                      L"`Directory`");
    package.makeTable(L"Component",
                      L"`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, "
                      L"`Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72)",
                      L"`Component`");
    package.makeTable(L"Feature",
                      L"`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64) LOCALIZABLE, "
                      L"`Description` CHAR(255) LOCALIZABLE, `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), "
                      L"`Attributes` SHORT NOT NULL",
                      L"`Feature`");
    package.makeTable(L"FeatureComponents", L"`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL", L"`Feature_`, `Component_`");
    package.makeTable(L"File",
                      L"`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, "
                      L"`FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` SHORT NOT NULL",
                      L"`File`");
    package.makeTable(L"Media",
                      L"`DiskId` SHORT NOT NULL, `LastSequence` SHORT NOT NULL, `DiskPrompt` CHAR(64) LOCALIZABLE, "
                      L"`Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72)",
                      L"`DiskId`");
    package.makeTable(L"Registry",
                      L"`Registry` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL LOCALIZABLE, "
                      L"`Name` CHAR(255) LOCALIZABLE, `Value` LONGCHAR LOCALIZABLE, `Component_` CHAR(72) NOT NULL",
                      L"`Registry`");
    package.makeTable(L"Shortcut",
                      L"`Shortcut` CHAR(72) NOT NULL, `Directory_` CHAR(72) NOT NULL, `Name` CHAR(128) NOT NULL LOCALIZABLE, "
                      L"`Component_` CHAR(72) NOT NULL, `Target` CHAR(72) NOT NULL, `Arguments` CHAR(255), "
                      L"`Description` CHAR(255) LOCALIZABLE, `Hotkey` SHORT, `Icon_` CHAR(72), `IconIndex` SHORT, `ShowCmd` SHORT, "
                      L"`WkDir` CHAR(72)",
                      L"`Shortcut`");
    package.makeTable(L"MsiShortcutProperty",
                      L"`MsiShortcutProperty` CHAR(72) NOT NULL, `Shortcut_` CHAR(72) NOT NULL, `PropertyKey` CHAR(255) NOT NULL, "
                      L"`PropVariantValue` CHAR(255) NOT NULL",
                      L"`MsiShortcutProperty`");
    package.makeTable(L"RemoveFile",
                      L"`FileKey` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) LOCALIZABLE, "
                      L"`DirProperty` CHAR(72) NOT NULL, `InstallMode` SHORT NOT NULL",
                      L"`FileKey`");
    package.makeTable(L"Icon", L"`Name` CHAR(72) NOT NULL, `Data` OBJECT NOT NULL", L"`Name`");
    package.makeTable(L"Upgrade",
                      L"`UpgradeCode` CHAR(38) NOT NULL, `VersionMin` CHAR(20), `VersionMax` CHAR(20), `Language` CHAR(255), "
                      L"`Attributes` LONG NOT NULL, `Remove` CHAR(255), `ActionProperty` CHAR(72) NOT NULL",
                      L"`UpgradeCode`, `VersionMin`, `VersionMax`, `Language`, `Attributes`");
    package.makeTable(L"CustomAction",
                      L"`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255)", L"`Action`");
    package.makeTable(L"InstallExecuteSequence", L"`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT", L"`Action`");
}

void sayWhatBelongsWhere(Package& package, const fs::path& program, const fs::path& icon, const std::wstring& version) {
    const std::wstring name(text(Text::AppName));
    constexpr Value None{};
    const auto property = [&](const wchar_t* which, const std::wstring& value) { package.add(L"Property", {which, value}); };
    property(L"ProductName", name);
    property(L"Manufacturer", name);
    property(L"ProductVersion", version);
    property(L"ProductLanguage", L"1033");
    property(L"ProductCode", newId());  // each file is a product of its own, so even the same version is replaced
    property(L"UpgradeCode", AllVersions);
    property(L"SecureCustomProperties", L"NEWER;OLDER");
    property(L"ARPPRODUCTICON", L"App.ico");
    property(L"ARPNOMODIFY", L"1");  // there is nothing to choose
    property(L"REINSTALLMODE", L"amus");  // what this file brings counts, also if it has the same version
    property(L"REBOOT", L"ReallySuppress");
    package.add(L"Icon", {L"App.ico", Stream{icon}});

    package.add(L"Directory", {L"TARGETDIR", None, L"SourceDir"});
    package.add(L"Directory", {L"LocalAppDataFolder", L"TARGETDIR", L"."});
    package.add(L"Directory", {L"ProgramsFolder", L"LocalAppDataFolder", L"Programs"});
    package.add(L"Directory", {AppFolder, L"ProgramsFolder", named(name)});
    package.add(L"Directory", {L"ProgramMenuFolder", L"TARGETDIR", L"."});

    package.add(L"Feature", {L"All", None, name, None, 0, 1, AppFolder, static_cast<int>(msidbFeatureAttributesUIDisallowAbsent)});
    package.add(L"FeatureComponents", {L"All", Component});
    package.add(L"Component", {Component, ComponentId, AppFolder,
                               static_cast<int>(msidbComponentAttributesRegistryKeyPath | msidbComponentAttributes64bit), None, L"Place"});
    // For one person Windows wants something in that person's registry to tell by.
    package.add(L"Registry", {L"Place", static_cast<int>(msidbRegistryRootCurrentUser), L"Software\\Snipping", L"Place",
                              L"[" + std::wstring(AppFolder) + L"]", Component});

    wchar_t fileVersion[64]{};
    wchar_t language[64]{};
    DWORD versionSize = 64;
    DWORD languageSize = 64;
    check(MsiGetFileVersionW(program.c_str(), fileVersion, &versionSize, language, &languageSize), L"the version of the program");
    package.add(L"File", {Program, Component, L"SNIPPING.EXE|" + std::wstring(Program), static_cast<int>(fs::file_size(program)), fileVersion,
                          language, static_cast<int>(msidbFileAttributesVital), 1});
    package.add(L"Media", {1, 1, None, L"#" + std::wstring(Cabinet), None, None});
    package.add(L"RemoveFile", {L"TheFolder", Component, None, AppFolder, static_cast<int>(msidbRemoveFileInstallModeOnRemove)});
    package.add(L"Shortcut", {L"Start", L"ProgramMenuFolder", named(name), Component, L"[#" + std::wstring(Program) + L"]", None,
                              std::wstring(text(Text::StartDescription)), None, None, None, None, AppFolder});
    package.add(L"MsiShortcutProperty", {L"StartId", L"Start", L"System.AppUserModel.ID", AppId});
    package.add(L"Upgrade", {AllVersions, None, version, None, static_cast<int>(msidbUpgradeAttributesVersionMaxInclusive), None, L"OLDER"});
    package.add(L"Upgrade", {AllVersions, version, None, None, static_cast<int>(msidbUpgradeAttributesOnlyDetect), None, L"NEWER"});
}

// Windows does each step in this order. The numbers are the usual ones.
void sayInWhatOrder(Package& package) {
    constexpr int Always = msidbCustomActionTypeContinue;  // goes on if it fails
    constexpr int RunInstalled = msidbCustomActionTypeExe | msidbCustomActionTypeSourceFile;
    constexpr int RunInFolder = msidbCustomActionTypeExe | msidbCustomActionTypeDirectory;
    constexpr int NoWaiting = msidbCustomActionTypeAsync | msidbCustomActionTypeContinue;
    constexpr int SayAndStop = msidbCustomActionTypeTextData | msidbCustomActionTypeSourceFile;

    const auto step = [&](const wchar_t* action, int number, const wchar_t* condition = L"") {
        package.add(L"InstallExecuteSequence", {action, std::wstring(condition), number});
    };
    const auto ownStep = [&](const wchar_t* action, int number, const wchar_t* condition, int type, const wchar_t* source,
                             const std::wstring& target) {
        package.add(L"CustomAction", {action, type, std::wstring(source), target});
        step(action, number, condition);
    };
    using namespace snip;
    step(L"FindRelatedProducts", 25);
    ownStep(L"StayWithNewer", 30, L"NEWER AND NOT Installed", SayAndStop, L"", std::wstring(text(Text::NewerIsInstalled)));
    step(L"ValidateProductID", 700);
    step(L"CostInitialize", 800);
    step(L"FileCost", 900);
    step(L"CostFinalize", 1000);
    // Before Windows looks whether the file is in use. It is run by its place, since for another
    // version this isn't a file of ours yet.
    ownStep(L"EndIt", 1300, L"Installed OR OLDER", RunInFolder | Always, AppFolder,
            L"\"[AppFolder]" + std::wstring(Program) + L"\" " + EndWord);
    step(L"InstallValidate", 1400);
    step(L"InstallInitialize", 1500);
    step(L"RemoveExistingProducts", 1510);
    constexpr wchar_t IsRemoved[] = L"REMOVE=\"ALL\" AND NOT UPGRADINGPRODUCTCODE";
    ownStep(L"SaveRest", 1550, IsRemoved, RunInstalled | Always, Program, SaveRestWord);
    step(L"ProcessComponents", 1600);
    step(L"UnpublishFeatures", 1800);
    step(L"RemoveRegistryValues", 2600);
    step(L"RemoveShortcuts", 3200);
    // Not before everything else has gone well, since nobody can take this back.
    constexpr int CleanUpType = RunInstalled | Always | msidbCustomActionTypeInScript;
    ownStep(L"CleanUp", 3490, (std::wstring(IsRemoved) + L" AND UILevel > 2").c_str(), CleanUpType, Program, CleanUpWord);
    ownStep(L"CleanUpSilently", 3491, (std::wstring(IsRemoved) + L" AND UILevel = 2").c_str(), CleanUpType, Program,
            std::wstring(CleanUpWord) + L" " + QuietWord);
    step(L"RemoveFiles", 3500);
    step(L"RemoveFolders", 3600);
    step(L"CreateFolders", 3700);
    step(L"InstallFiles", 4000);
    step(L"CreateShortcuts", 4500);
    step(L"WriteRegistryValues", 5000);
    step(L"RegisterUser", 6000);
    step(L"RegisterProduct", 6100);
    step(L"PublishFeatures", 6300);
    step(L"PublishProduct", 6400);
    step(L"InstallFinalize", 6600);
    // The first time it shows its settings, but not to someone who has told Windows to be silent.
    ownStep(L"StartIt", 6700, L"NOT Installed AND NOT OLDER AND UILevel > 2", RunInstalled | NoWaiting, Program, NewWord);
    ownStep(L"StartItSilently", 6710, L"NOT Installed AND NOT OLDER AND UILevel = 2", RunInstalled | NoWaiting, Program,
            std::wstring(NewWord) + L" " + QuietWord);
    ownStep(L"StartItAgain", 6720, L"OLDER OR (Installed AND NOT REMOVE=\"ALL\")", RunInstalled | NoWaiting, Program, UpdatedWord);
    // The same if it was canceled or failed, for what is in place again then. Windows has two numbers
    // for that.
    const std::wstring again = L"\"[AppFolder]" + std::wstring(Program) + L"\" " + UpdatedWord;
    ownStep(L"StartAfterCancel", -2, L"Installed OR OLDER", RunInFolder | NoWaiting, AppFolder, again);
    ownStep(L"StartAfterFailure", -3, L"Installed OR OLDER", RunInFolder | NoWaiting, AppFolder, again);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) {
        std::fputs("MakeSetup <program.exe> <icon.ico> <setup.msi> <version>\n", stderr);
        return 2;
    }
    const fs::path program = argv[1];
    const fs::path setup = argv[3];
    const fs::path cabinet = setup.wstring() + L".cab";
    std::error_code ignored;
    int result = 0;
    try {
        fs::remove(setup);
        pack(program, cabinet);
        Package package(setup);
        makeTables(package);
        sayWhatBelongsWhere(package, program, argv[2], argv[4]);
        sayInWhatOrder(package);
        package.add(L"_Streams", {std::wstring(Cabinet), Stream{cabinet}});
        package.describe(std::wstring(text(Text::AppName)), newId());
        package.finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "MakeSetup: %s\n", error.what());
        fs::remove(setup, ignored);
        result = 1;
    }
    fs::remove(cabinet, ignored);
    return result;
}
