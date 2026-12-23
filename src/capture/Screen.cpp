#include "capture/Screen.h"

namespace snip::capture {

namespace {

Time redrawOf(const wchar_t* name) {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    // 0 and 1 mean "the usual rate", which Windows doesn't name.
    const bool known = EnumDisplaySettingsW(name, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1;
    return std::chrono::duration_cast<Time>(std::chrono::seconds(1)) / (known ? mode.dmDisplayFrequency : 60);
}

}  // namespace

std::vector<Screen> findScreens() {
    ComPtr<IDXGIFactory1> factory;
    require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    std::vector<Screen> screens;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) == S_OK; ++a) {
        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, output.ReleaseAndGetAddressOf()) == S_OK; ++o) {
            DXGI_OUTPUT_DESC desc{};
            require(output->GetDesc(&desc), "IDXGIOutput::GetDesc");
            if (!desc.AttachedToDesktop) {
                continue;
            }
            Screen screen;
            require(output.As(&screen.output), "IDXGIOutput1");
            screen.adapter = adapter;
            screen.name = desc.DeviceName;
            const RECT& area = desc.DesktopCoordinates;
            screen.area = {area.left, area.top, area.right, area.bottom};
            screen.redraw = redrawOf(desc.DeviceName);
            screen.turned = desc.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
                            desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED;
            screens.push_back(std::move(screen));
        }
    }
    return screens;
}

}  // namespace snip::capture
