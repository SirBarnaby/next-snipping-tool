#include <windows.h>

#include <crtdbg.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <initializer_list>

// Part of every test on Windows. A failure is printed and ends the test. Windows would rather
// show a dialog, which nobody closes while tests run, on a desktop that is in use.
namespace {

[[noreturn]] void sayWhatWasThrown() {
    try {
        if (const auto thrown = std::current_exception()) {
            std::rethrow_exception(thrown);
        }
        std::fputs("ended without an exception\n", stderr);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "nobody caught: %s\n", error.what());
    } catch (...) {
        std::fputs("nobody caught what was thrown\n", stderr);
    }
    std::abort();
}

[[maybe_unused]] const bool failsQuietly = [] {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _CALL_REPORTFAULT);
    std::set_terminate(sayWhatWasThrown);
#ifdef _DEBUG
    for (const int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
#endif
    return true;
}();

}  // namespace
