#include "Check.h"
#include "core/Settings.h"

#include <map>
#include <string>

using namespace snip;

namespace {

using Values = std::map<std::wstring, std::uint32_t>;

Settings loadFrom(const Values& values) {
    return loadSettings([&](const wchar_t* name) -> std::optional<std::uint32_t> {
        const auto found = values.find(name);
        return found == values.end() ? std::nullopt : std::optional(found->second);
    });
}

Values saved(const Settings& settings, const Settings& before) {
    Values values;
    saveSettings(settings, before, [&](const wchar_t* name, std::uint32_t value) { values[name] = value; });
    return values;
}

void startsWithExtras() {
    CHECK(loadFrom({}) == Settings{});
    CHECK(lookOf({}) == Look::WithExtras);
}

void oneClickRemovesEveryExtra() {
    Settings settings;
    applyLook(settings, Look::LikeWindows);
    CHECK(lookOf(settings) == Look::LikeWindows);
    CHECK(!settings.gifButton && !settings.delayButton && !settings.panelButton && !settings.folderButton && !settings.settingsButton);
    CHECK(!settings.guideLines && !settings.showPanel);
    CHECK(!settings.previewPin && !settings.previewDraw && !settings.previewMove);
    CHECK(!settings.trayIcon && !settings.explorerMenu && !settings.hints);
    // These change how things work, not how much there is to see.
    CHECK(settings.pinOnEveryDesktop && settings.takeKeys.isOn && settings.keepSnipsForADay && settings.gifPointer && !settings.pointerInSnips);

    settings.guideLines = true;
    CHECK(lookOf(settings) == Look::Custom);
    applyLook(settings, Look::Custom);  // it already is, so nothing changes
    CHECK(settings.guideLines);
    Settings other;
    other.gifPointer = false;  // no extra, so it stays as it is
    copyExtras(other, settings);
    CHECK(lookOf(other) == Look::Custom && other.guideLines && !other.gifButton && !other.gifPointer);
    applyLook(settings, Look::WithExtras);
    CHECK(settings == Settings{});
}

void hiddenRowsDontCount() {
    Settings settings;
    applyLook(settings, Look::LikeWindows);
    settings.panelColor = true;  // a row of a panel that is off
    CHECK(lookOf(settings) == Look::LikeWindows);
    settings.showPanel = true;
    CHECK(lookOf(settings) == Look::Custom);
}

void resetsOnePage() {
    Settings settings;
    settings.gifFramesPerSecond = 50;
    settings.gifPointer = false;
    settings.useAccent = false;
    settings.delayButton = false;
    resetPage(settings, SettingsPage::Gif);
    CHECK(settings.gifFramesPerSecond == 20 && settings.gifPointer);
    CHECK(!settings.useAccent && !settings.delayButton);

    settings.pinKeys.isOn = false;
    settings.saveKeys.key = 'K';
    resetPage(settings, SettingsPage::Shortcuts);
    CHECK(settings.pinKeys == Settings{}.pinKeys && settings.saveKeys == Settings{}.saveKeys);

    applyLook(settings, Look::LikeWindows);
    settings.panelInCorner = true;
    resetPage(settings, SettingsPage::Panel);
    CHECK(lookOf(settings) == Look::LikeWindows);  // no extra comes back
    CHECK(settings.useAccent && !settings.panelInCorner);
}

void writesOnlyWhatChangedAndReadsItBack() {
    CHECK(saved({}, {}).empty());
    Settings settings;
    settings.showPanel = false;
    settings.gifFramesPerSecond = 33;
    const Values values = saved(settings, {});
    CHECK((values == Values{{L"Panel", 0}, {L"GifFramesPerSecond", 33}}));
    CHECK(loadFrom(values) == settings);

    // Everything different from a new install, so a missing or doubled name would show.
    Settings everything;
    applyLook(everything, Look::LikeWindows);
    everything.useAccent = everything.pinOnEveryDesktop = everything.keepSnipsForADay = false;
    everything.gifPointer = false;
    everything.takeKeys = {.key = key::PrintScreen};
    everything.pinKeys = {.key = 'P', .ctrl = true, .alt = true};
    everything.saveKeys.isOn = false;
    everything.gifKeys = {.key = key::F1, .win = true, .isOn = false};
    everything.panelInCorner = true;
    everything.gifFramesPerSecond = 50;
    everything.gifUpdatesPerSecond = 10;
    CHECK(loadFrom(saved(everything, {})) == everything);
}

void readsWhatOtherVersionsWrote() {
    CHECK(loadFrom({{L"SomethingNew", 7}}) == Settings{});
    CHECK(loadFrom({{L"Panel", 2}, {L"GifFramesPerSecond", 60}, {L"GifUpdatesPerSecond", 3}, {L"GuideLines", 0xFFFFFFFF}, {L"PinKeys", 7}}) == Settings{});
}

void staysLikeWindowsWithLaterExtras() {
    Settings like;
    applyLook(like, Look::LikeWindows);
    Values values = saved(like, {});
    CHECK(lookOf(loadFrom(values)) == Look::LikeWindows);
    values.erase(L"DrawTools");  // as from a version that didn't have them yet
    CHECK(loadFrom(values) == like);

    // A part of a panel that is off can be on, and shows as little as the rest.
    values[L"PanelColor"] = 1;
    CHECK(lookOf(loadFrom(values)) == Look::LikeWindows && !loadFrom(values).drawTools && loadFrom(values).panelColor);

    // Who turned most of them off by hand has not asked for that look.
    Settings nearly = like;
    nearly.drawTools = true;
    values = saved(nearly, {});
    CHECK(!values.contains(L"DrawTools") && loadFrom(values) == nearly);
    // And after leaving the look, nothing is turned off any more.
    Values now = saved(like, {});
    for (const auto& [name, value] : saved(nearly, like)) {
        now[name] = value;
    }
    CHECK(loadFrom(now) == nearly);
}

}  // namespace

int main() {
    startsWithExtras();
    oneClickRemovesEveryExtra();
    hiddenRowsDontCount();
    resetsOnePage();
    writesOnlyWhatChangedAndReadsItBack();
    readsWhatOtherVersionsWrote();
    staysLikeWindowsWithLaterExtras();
    return snip::test::checkResult();
}
