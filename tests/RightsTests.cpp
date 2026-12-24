// This program starts itself once more with fewer rights, and lets that one look at a window of ours that
// nobody sees.

#include "Check.h"
#include "OnWindows.h"
#include "win/Rights.h"

#include "../probes/FewerRights.h"

#include <cstdint>
#include <cstdlib>
#include <string>

using namespace snip;

int wmain(int argc, wchar_t** argv) {
    if (argc == 2) {
        const auto window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(std::wcstoull(argv[1], nullptr, 10)));
        return hasMoreRights(window) ? 1 : 0;
    }
    const Owned<HWND, DestroyWindow> window(CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr));
    CHECK(window && !hasMoreRights(window.get()) && !hasMoreRights(nullptr));
    const auto askedBy = [&](const wchar_t* rights) {
        const std::wstring words = std::to_wstring(reinterpret_cast<std::uintptr_t>(window.get()));
        const Handle other = rights ? probe::startWithFewerRights(test::thisProgram(), words, rights) : test::startAgain(test::thisProgram(), words);
        CHECK(other && WaitForSingleObject(other.get(), test::Patience) == WAIT_OBJECT_0);
        return test::exitCodeOf(other);
    };
    CHECK(askedBy(nullptr) == 0);           // one like us
    CHECK(askedBy(probe::LowRights) == 1);  // for that one we are what an administrator's program is for us
    return test::checkResult();
}
