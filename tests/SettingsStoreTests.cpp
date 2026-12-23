// Uses a place of its own in the user's registry and removes it again.

#include "Check.h"
#include "settings/SettingsStore.h"

#include <chrono>
#include <cstdio>
#include <string>

using namespace snip;

namespace {

class TestPlace {
public:
    TestPlace() : name_(L"Software\\SnippingTest" + std::to_wstring(GetCurrentProcessId())) {}
    ~TestPlace() { RegDeleteTreeW(HKEY_CURRENT_USER, name_.c_str()); }
    TestPlace(const TestPlace&) = delete;
    TestPlace& operator=(const TestPlace&) = delete;
    [[nodiscard]] const std::wstring& name() const { return name_; }

private:
    std::wstring name_;
};

void keepsSettings(const std::wstring& place) {
    Settings settings;
    settings.guideLines = false;
    settings.gifFramesPerSecond = 50;
    {
        const SettingsStore store(place);
        CHECK(store.load() == Settings{});
        store.save(settings, {});
    }
    CHECK(SettingsStore(place).load() == settings);

    // Text where a number belongs is ignored.
    RegSetKeyValueW(HKEY_CURRENT_USER, place.c_str(), L"GuideLines", REG_SZ, L"no", 6);
    settings.guideLines = true;
    CHECK(SettingsStore(place).load() == settings);
}

void keepsFolders(const std::wstring& place) {
    FolderSettings folders;
    folders.numbered[0] = L"D:\\Client work";
    folders.numbered[2] = std::wstring(L"C:\\") + wchar_t{0x00D5} + wchar_t{0x6F22};  // letters of any language
    folders.chosen = folders.numbered[0];
    folders.lastUsed = L"\\\\server\\share";
    {
        const SettingsStore store(place);
        CHECK(store.loadFolders() == FolderSettings{});
        store.saveFolders(folders, {});
    }
    const SettingsStore store(place);
    CHECK(store.loadFolders() == folders);

    FolderSettings stopped = folders;
    stopped.chosen.clear();
    stopped.numbered[0].clear();
    store.saveFolders(stopped, folders);
    CHECK(store.loadFolders() == stopped);
    CHECK(store.loadFolders().numbered[2] == folders.numbered[2]);  // keeps its number
}

void tellsOfChanges(const std::wstring& place) {
    SettingsStore app(place);
    HANDLE changed = app.watch().changed();
    const SettingsStore window(place);  // stands for the settings window
    CHECK(WaitForSingleObject(changed, 0) == WAIT_TIMEOUT);
    for (const bool on : {false, true}) {
        const Settings before = window.load();
        Settings after = before;
        after.showPanel = on;
        window.save(after, before);
        CHECK(WaitForSingleObject(changed, 2000) == WAIT_OBJECT_0);
        app.watch().listenAgain();
        CHECK(app.load().showPanel == on);
        CHECK(WaitForSingleObject(changed, 50) == WAIT_TIMEOUT);  // listening again is no change
    }
    const FolderSettings before = window.loadFolders();
    FolderSettings after = before;
    after.chosen = L"E:\\";
    window.saveFolders(after, before);
    CHECK(WaitForSingleObject(changed, 2000) == WAIT_OBJECT_0);
}

void saysHowQuickItIs(const std::wstring& place) {
    const SettingsStore store(place);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) {
        (void)store.load();
        (void)store.loadFolders();
    }
    const std::chrono::duration<double, std::milli> all = std::chrono::steady_clock::now() - start;
    std::printf("reading everything: %.3f ms\n", all.count() / 100);
}

}  // namespace

int main() {
    const TestPlace place;
    keepsSettings(place.name());
    keepsFolders(place.name());
    tellsOfChanges(place.name());
    saysHowQuickItIs(place.name());
    return snip::test::checkResult();
}
