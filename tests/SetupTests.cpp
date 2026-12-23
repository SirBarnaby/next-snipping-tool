// Reads the setup file with Windows' own installer, as if it were about to be installed. Nothing is.
// A real installation is tried on a machine of GitHub's, see probes/setup.
//
//   SetupTests <setup.msi> <program.exe>

#include "Check.h"
#include "OnWindows.h"
#include "files/Disk.h"
#include "text/Text.h"

#include <windows.h>

#include <objbase.h>
#include <shlobj.h>
#undef PID_SECURITY
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <setupapi.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::wstring fieldOf(MSIHANDLE record, UINT field) {
    DWORD size = 0;
    MsiRecordGetStringW(record, field, const_cast<wchar_t*>(L""), &size);
    std::wstring words(++size, L'\0');
    MsiRecordGetStringW(record, field, words.data(), &size);
    words.resize(size);
    return words;
}

void forEach(MSIHANDLE database, const std::wstring& query, const std::function<void(MSIHANDLE record)>& act) {
    PMSIHANDLE view;
    CHECK(MsiDatabaseOpenViewW(database, query.c_str(), &view) == ERROR_SUCCESS && MsiViewExecute(view, 0) == ERROR_SUCCESS);
    for (;;) {
        PMSIHANDLE record;
        if (MsiViewFetch(view, &record) != ERROR_SUCCESS) {
            return;
        }
        act(record);
    }
}

std::wstring propertyOf(MSIHANDLE product, const wchar_t* name) {
    wchar_t value[512]{};
    DWORD size = 512;
    MsiGetPropertyW(product, name, value, &size);
    return value;
}

std::wstring placeOf(MSIHANDLE product, const wchar_t* folder) {
    wchar_t path[512]{};
    DWORD size = 512;
    CHECK(MsiGetTargetPathW(product, folder, path, &size) == ERROR_SUCCESS);
    return path;
}

std::wstring knownFolder(const KNOWNFOLDERID& which) {
    wchar_t* path = nullptr;
    SHGetKnownFolderPath(which, KF_FLAG_DONT_VERIFY, nullptr, &path);
    const std::wstring folder(path ? path : L"");
    CoTaskMemFree(path);
    return folder;
}

void goesWhereItBelongs(const std::wstring& setup) {
    MsiSetInternalUI(INSTALLUILEVEL_NONE, nullptr);
    PMSIHANDLE product;
    CHECK(MsiOpenPackageExW(setup.c_str(), MSIOPENPACKAGEFLAGS_IGNOREMACHINESTATE, &product) == ERROR_SUCCESS);
    const std::wstring name(snip::text(snip::Text::AppName));
    CHECK(propertyOf(product, L"ProductName") == name);
    CHECK(propertyOf(product, L"ALLUSERS").empty());  // for one person
    for (const wchar_t* const step : {L"CostInitialize", L"FileCost", L"CostFinalize"}) {
        CHECK(MsiDoActionW(product, step) == ERROR_SUCCESS);
    }
    CHECK(placeOf(product, L"AppFolder") == knownFolder(FOLDERID_LocalAppData) + L"\\Programs\\" + name + L"\\");
    CHECK(placeOf(product, L"ProgramMenuFolder") == knownFolder(FOLDERID_Programs) + L"\\");

    PMSIHANDLE database = MsiGetActiveDatabase(product);
    std::map<int, std::wstring> order;
    forEach(database, L"SELECT `Action`, `Condition`, `Sequence` FROM `InstallExecuteSequence`", [&](MSIHANDLE record) {
        CHECK(MsiEvaluateConditionW(product, fieldOf(record, 2).c_str()) != MSICONDITION_ERROR);
        CHECK(order.emplace(MsiRecordGetInteger(record, 3), fieldOf(record, 1)).second);  // no two at the same time
    });
    const auto when = [&](const wchar_t* step) {
        return std::ranges::find(order, step, [](const auto& each) { return each.second; })->first;
    };
    CHECK(when(L"EndIt") < when(L"InstallValidate") && when(L"CleanUp") < when(L"RemoveFiles") && when(L"CleanUpSilently") < when(L"RemoveFiles"));
    CHECK(when(L"SaveRest") < when(L"CleanUpSilently") && order.at(-2) == L"StartAfterCancel" && order.at(-3) == L"StartAfterFailure");
    CHECK(when(L"InstallInitialize") < when(L"RemoveExistingProducts") && when(L"InstallFinalize") < when(L"StartIt"));

    // Which of its own steps are taken
    const auto taken = [&](std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> facts) {
        for (const wchar_t* const each : {L"Installed", L"OLDER", L"NEWER", L"REMOVE", L"UPGRADINGPRODUCTCODE"}) {
            MsiSetPropertyW(product, each, L"");
        }
        for (const auto& [property, value] : facts) {
            MsiSetPropertyW(product, property, value);
        }
        std::vector<std::wstring> steps;
        forEach(database, L"SELECT `CustomAction`.`Action`, `Condition` FROM `CustomAction`, `InstallExecuteSequence` WHERE "
                          L"`CustomAction`.`Action` = `InstallExecuteSequence`.`Action` AND `Sequence` > 0 ORDER BY `Sequence`",
                [&](MSIHANDLE record) {
                    if (MsiEvaluateConditionW(product, fieldOf(record, 2).c_str()) == MSICONDITION_TRUE) {
                        steps.push_back(fieldOf(record, 1));
                    }
                });
        return steps;
    };
    using Steps = std::vector<std::wstring>;
    CHECK((taken({}) == Steps{L"StartItSilently"}));  // nothing is shown in this test
    CHECK((taken({{L"OLDER", L"{1}"}}) == Steps{L"EndIt", L"StartItAgain"}));
    CHECK((taken({{L"NEWER", L"{1}"}})[0] == L"StayWithNewer"));
    CHECK((taken({{L"Installed", L"1"}, {L"REMOVE", L"ALL"}}) == Steps{L"EndIt", L"SaveRest", L"CleanUpSilently"}));
    // The one before, while the next one takes its place
    CHECK((taken({{L"Installed", L"1"}, {L"REMOVE", L"ALL"}, {L"UPGRADINGPRODUCTCODE", L"{1}"}}) == Steps{L"EndIt"}));
}

void asksForNoAdministrator(const std::wstring& setup) {
    PMSIHANDLE summary;
    CHECK(MsiGetSummaryInformationW(0, setup.c_str(), 0, &summary) == ERROR_SUCCESS);
    UINT type = 0;
    INT value = 0;
    CHECK(MsiSummaryInfoGetPropertyW(summary, PID_WORDCOUNT, &type, &value, nullptr, nullptr, nullptr) == ERROR_SUCCESS);
    CHECK((value & 8) != 0);
}

void bringsTheWholeProgram(const std::wstring& setup, const std::wstring& program, const fs::path& folder) {
    PMSIHANDLE database;
    CHECK(MsiOpenDatabaseW(setup.c_str(), MSIDBOPEN_READONLY, &database) == ERROR_SUCCESS);
    const fs::path cabinet = folder / L"app.cab";
    forEach(database, L"SELECT `Data` FROM `_Streams` WHERE `Name` = 'app.cab'", [&](MSIHANDLE record) {
        std::ofstream file(cabinet, std::ios::binary);
        std::vector<char> part(1 << 16);
        for (DWORD size = static_cast<DWORD>(part.size()); MsiRecordReadStream(record, 1, part.data(), &size) == ERROR_SUCCESS && size > 0;
             size = static_cast<DWORD>(part.size())) {
            file.write(part.data(), static_cast<std::streamsize>(size));
        }
    });
    struct Unpacked {
        std::vector<std::wstring> names;  // by these the installer finds its files
        fs::path file;
    } unpacked{{}, folder / L"unpacked"};
    CHECK(SetupIterateCabinetW(
        cabinet.c_str(), 0,
        [](PVOID context, UINT what, UINT_PTR data, UINT_PTR) -> UINT {
            if (what != SPFILENOTIFY_FILEINCABINET) {
                return NO_ERROR;
            }
            auto& unpacked = *static_cast<Unpacked*>(context);
            auto& found = *reinterpret_cast<FILE_IN_CABINET_INFO_W*>(data);
            unpacked.names.emplace_back(found.NameInCabinet);
            wcscpy_s(found.FullTargetName, unpacked.file.c_str());
            return FILEOP_DOIT;
        },
        &unpacked));
    const auto packed = snip::files::readWhole(unpacked.file.wstring());
    CHECK(packed && packed == snip::files::readWhole(program));
    forEach(database, L"SELECT `FileSize`, `Version`, `File` FROM `File`", [&](MSIHANDLE record) {
        CHECK(unpacked.names == std::vector{fieldOf(record, 3)});
        CHECK(packed && static_cast<std::size_t>(MsiRecordGetInteger(record, 1)) == packed->size());
        CHECK(!fieldOf(record, 2).empty());
    });
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 2;
    }
    const std::wstring setup = fs::absolute(argv[1]).make_preferred().wstring();
    const snip::test::OwnFolder folder;
    asksForNoAdministrator(setup);
    bringsTheWholeProgram(setup, fs::absolute(argv[2]).make_preferred().wstring(), folder.path());
    goesWhereItBelongs(setup);
    return snip::test::checkResult();
}
