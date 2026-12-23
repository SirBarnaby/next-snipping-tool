// Tooltips of a window that is never shown. Whether they come up is up to Windows and the mouse, but
// it has to know them.

#include "Check.h"
#include "ui/Tips.h"
#include "win/OutOfPictures.h"

#include <commctrl.h>

#include <string>

using namespace snip;

int main() {
    const Owned<HWND, DestroyWindow> window(
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -30000, -30000, 200, 50, nullptr, nullptr, nullptr, nullptr));
    ui::Tips tips(window.get());
    CHECK(tips.window() && isOutOfPictures(tips.window()));
    const auto count = [&] { return SendMessageW(tips.window(), TTM_GETTOOLCOUNT, 0, 0); };
    tips.set({{.place = {0, 0, 50, 50}, .words = L"Rectangular snip"}, {.place = {50, 0, 100, 50}, .words = L"Panel (Tab)"}});
    CHECK(count() == 2);
    const auto wordsAt = [&](UINT_PTR which) {
        wchar_t words[100]{};
        TOOLINFOW tool{};
        tool.cbSize = TTTOOLINFOW_V2_SIZE;
        tool.hwnd = window.get();
        tool.uId = which;
        tool.lpszText = words;
        SendMessageW(tips.window(), TTM_GETTEXTW, 100, reinterpret_cast<LPARAM>(&tool));
        return std::wstring(words);
    };
    CHECK(wordsAt(0) == L"Rectangular snip" && wordsAt(1) == L"Panel (Tab)");
    tips.set({{.place = {0, 0, 50, 50}, .words = L"Close (Esc)"}});
    CHECK(count() == 1 && wordsAt(0) == L"Close (Esc)");
    tips.set({});
    CHECK(count() == 0);
    return test::checkResult();
}
