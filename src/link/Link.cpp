#include "link/Link.h"

#include "win/HiddenWindow.h"

#include <utility>

namespace snip::link {

namespace {

constexpr UINT PatienceMs = 3000;

std::wstring className(Role role, const std::wstring& apart) {
    const wchar_t* const name = role == Role::App        ? L"SnippingApp"
                                : role == Role::Settings ? L"SnippingSettings"
                                                         : L"SnippingEditor";
    return name + apart;
}

}  // namespace

Link::Link(Role role, Heard heard, const std::wstring& apart)
    : heard_(std::move(heard)),
      window_(makeHiddenWindow(className(role, apart), onMessage, this, Hears::Messages)) {}

Link::~Link() {
    DestroyWindow(window_);
}

void Link::letComeForward(HWND to) noexcept {
    DWORD process = 0;
    if (GetWindowThreadProcessId(to, &process) != 0) {
        AllowSetForegroundWindow(process);
    }
}

HWND Link::find(Role role, const std::wstring& apart) noexcept {
    return FindWindowExW(HWND_MESSAGE, nullptr, className(role, apart).c_str(), nullptr);
}

bool Link::send(HWND to, const Message& message, HWND from) {
    std::vector<std::byte> bytes = pack(message);
    COPYDATASTRUCT data{};
    data.cbData = static_cast<DWORD>(bytes.size());
    data.lpData = bytes.data();
    DWORD_PTR answer = FALSE;
    // Messages for us get through while we wait, so two that send at once don't block each other.
    return SendMessageTimeoutW(to, WM_COPYDATA, reinterpret_cast<WPARAM>(from), reinterpret_cast<LPARAM>(&data),
                               SMTO_ABORTIFHUNG, PatienceMs, &answer) != 0 &&
           answer == TRUE;
}

LRESULT CALLBACK Link::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<Link*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message != WM_COPYDATA || !self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        const auto& given = *reinterpret_cast<const COPYDATASTRUCT*>(data);
        const auto heard = unpack({static_cast<const std::byte*>(given.lpData), given.cbData});
        return heard && self->heard_(*heard, reinterpret_cast<HWND>(wide)) ? TRUE : FALSE;
    } catch (...) {
        return FALSE;  // the sender keeps what it has
    }
}

}  // namespace snip::link
