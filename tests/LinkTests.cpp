// Two processes talk to each other: this one as the app, and itself once more as the editor.

#include "Check.h"
#include "link/Link.h"
#include "win/Handle.h"

#include <cstdio>
#include <optional>
#include <string>

using namespace snip::link;
using What = Message::What;

namespace {

// Handles messages until something holds. False if it doesn't in time.
template <typename Holds>
bool waitFor(Holds holds) {
    const ULONGLONG end = GetTickCount64() + 5000;
    while (!holds()) {
        if (GetTickCount64() > end) {
            return false;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
    return true;
}

const Message::Saved WhereItIs{.place = L"D:\\Client work\\finished.gif", .stamp = 7};

// Its exit code says what went wrong.
int editor(const std::wstring& apart) {
    std::optional<Message> answer;
    const Link link(
        Role::Editor,
        [&](const Message& message, HWND) {
            answer = message;
            return true;
        },
        apart);
    HWND app = Link::find(Role::App, apart);
    if (!app) {
        return 10;
    }
    if (!link.send(app, {.what = What::SaveGif, .recording = 42, .file = L"C:\\Own\\finished.gif"})) {
        return 11;
    }
    if (!waitFor([&] { return answer.has_value(); })) {
        return 12;
    }
    return *answer == Message{.what = What::GifSaved, .recording = 42, .saved = WhereItIs} ? 0 : 13;
}

void saysWhereTheGifWent(const wchar_t* program, const std::wstring& apart) {
    std::optional<Message> asked;
    HWND from = nullptr;
    const Link app(
        Role::App,
        [&](const Message& message, HWND sender) {
            asked = message;
            from = sender;
            return true;
        },
        apart);

    std::wstring command = L"\"" + std::wstring(program) + L"\" editor " + apart;
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION process{};
    CHECK(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start,
                         &process));
    const snip::Handle running(process.hProcess);
    CloseHandle(process.hThread);
    CHECK(waitFor([&] { return asked.has_value(); }));
    if (asked) {
        CHECK((*asked == Message{.what = What::SaveGif, .recording = 42, .file = L"C:\\Own\\finished.gif"}));
        CHECK(app.send(from, {.what = What::GifSaved, .recording = 42, .saved = WhereItIs}));
    }
    CHECK(waitFor([&] { return WaitForSingleObject(running.get(), 0) == WAIT_OBJECT_0; }));
    DWORD code = 1;
    GetExitCodeProcess(running.get(), &code);
    CHECK(code == 0);
    CHECK(!app.send(from, {.what = What::ComeForward}));  // the editor is gone
}

void saysNo(const std::wstring& apart) {
    const Link app(Role::App, [](const Message&, HWND) { return false; }, apart);
    const Link other(
        Role::Settings, [](const Message&, HWND) -> bool { throw 1; }, apart);
    CHECK(Link::find(Role::Editor, apart) == nullptr);
    CHECK(!other.send(Link::find(Role::App, apart), {}));       // it refused
    CHECK(!app.send(Link::find(Role::Settings, apart), {}));  // it failed, and nothing got out
    CHECK(!app.send(nullptr, {}));

    COPYDATASTRUCT foreign{.dwData = 1, .cbData = 3, .lpData = const_cast<char*>("hi")};
    CHECK(SendMessageW(Link::find(Role::App, apart), WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&foreign)) == FALSE);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 3) {
        return editor(argv[2]);
    }
    const std::wstring apart = L"Test" + std::to_wstring(GetCurrentProcessId());
    saysWhereTheGifWent(argv[0], apart);
    CHECK(Link::find(Role::App, apart) == nullptr);
    saysNo(apart);
    return snip::test::checkResult();
}
