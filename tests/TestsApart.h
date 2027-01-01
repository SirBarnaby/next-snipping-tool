#pragma once

#include "Check.h"
#include "OnWindows.h"
#include "controls/ControlsWindow.h"

#include <windows.h>

#include <dbghelp.h>

#include <cstdio>
#include <filesystem>
#include <future>
#include <map>
#include <string>

// Tests that each run in a process of their own, all at once. As in the app: Windows' controls don't take a
// second window well once the first one was closed.
namespace snip::test {

using TestsByName = std::map<std::string, void (*)()>;

// Where every thread of a process is, for a debugger. It goes into the folder for temporary files.
inline void keepDump(HANDLE process, const std::string& name) {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / (std::filesystem::path(thisProgram()).stem().string() + " " + name + ".dmp");
    const Handle dump(CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    const bool isKept = MiniDumpWriteDump(process, GetProcessId(process), dump.get(),
                                          static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory),
                                          nullptr, nullptr, nullptr) != FALSE;
    std::fprintf(stderr, isKept ? "a dump of it is in \"%s\"\n" : "\"%s\" couldn't be written\n", file.filename().string().c_str());
}

inline bool passesApart(const std::string& name) {
    const Handle process = startAgain(thisProgram(), std::wstring(name.begin(), name.end()), 0);
    if (WaitForSingleObject(process.get(), 200'000) != WAIT_OBJECT_0) {
        std::fprintf(stderr, "%s took too long\n", name.c_str());
        keepDump(process.get(), name);
        TerminateProcess(process.get(), 1);
        WaitForSingleObject(process.get(), INFINITE);
    }
    return exitCodeOf(process) == 0;
}

inline int runHere(void (*test)()) {
    try {
        const controls::Controls controls;
        test();
        controls::Controls::endProcess(failures == 0 ? 0 : 1);
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
}

// What main() returns. The name of one of the tests is its only argument, if there is any.
inline int runApart(const TestsByName& tests, int count, char** arguments) {
    if (count == 2) {
        return runHere(tests.at(arguments[1]));
    }
    std::map<std::string, std::future<bool>> results;
    for (const auto& [name, test] : tests) {
        results[name] = std::async(std::launch::async, passesApart, name);
    }
    for (auto& [name, passes] : results) {
        if (!passes.get()) {
            std::fprintf(stderr, "%s didn't pass\n", name.c_str());
            CHECK(false);
        }
    }
    return checkResult();
}

}  // namespace snip::test
