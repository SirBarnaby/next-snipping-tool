#include "app/Program.h"
#include "recorder/editor/window/RunEditor.h"

#include <windows.h>

#include <shellapi.h>
#include <shobjidl.h>

#include <string>
#include <vector>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
    // All our windows are one app to the taskbar, whichever process they belong to.
    SetCurrentProcessExplicitAppUserModelID(L"Snipping.App");
    const std::vector<std::wstring> words(__wargv + 1, __wargv + __argc);
    snip::app::Setup setup = snip::app::usualSetup();
    setup.edit = snip::recorder::editor::runEditor;
    return snip::app::run(snip::readStartOrder(words), setup);
}
