#pragma once

#include "Check.h"

#include <windows.h>

#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include <chrono>
#include <string>
#include <thread>

namespace snip::test {

// Uses one of our windows with Windows' own controls the way Narrator does. For a thread of its
// own, while that of the window goes on.
class Reader {
public:
    explicit Reader(HWND window) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        // Asked from the outer window it doesn't get to the controls while that is cloaked.
        const HWND inside = FindWindowExW(window, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_))));
        CHECK(automation_ && SUCCEEDED(automation_->ElementFromHandle(inside, &root_)));
    }
    ~Reader() {
        root_.Reset();
        automation_.Reset();
        CoUninitialize();
    }
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    // Null if there is none, or it is hidden. Waits for it, because the controls make their parts
    // a little later.
    [[nodiscard]] Microsoft::WRL::ComPtr<IUIAutomationElement> find(const std::wstring& name, CONTROLTYPEID type) const {
        Microsoft::WRL::ComPtr<IUIAutomationElement> found = findNow(name, type);
        for (int i = 0; i < 100 && !found; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            found = findNow(name, type);
        }
        return found;
    }
    [[nodiscard]] Microsoft::WRL::ComPtr<IUIAutomationElement> findNow(const std::wstring& name, CONTROLTYPEID type) const {
        VARIANT words{};
        words.vt = VT_BSTR;
        words.bstrVal = SysAllocString(name.c_str());
        VARIANT kind{};
        kind.vt = VT_I4;
        kind.lVal = type;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> isNamed;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> isKind;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> both;
        automation_->CreatePropertyCondition(UIA_NamePropertyId, words, &isNamed);
        automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &isKind);
        automation_->CreateAndCondition(isNamed.Get(), isKind.Get(), &both);
        Microsoft::WRL::ComPtr<IUIAutomationElement> found;
        root_->FindFirst(TreeScope_Descendants, both.Get(), &found);
        SysFreeString(words.bstrVal);
        return found;
    }
    [[nodiscard]] bool has(const std::wstring& name, CONTROLTYPEID type) const { return find(name, type) != nullptr; }
    [[nodiscard]] bool hasNo(const std::wstring& name, CONTROLTYPEID type) const {
        for (int i = 0; i < 100 && findNow(name, type); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return !findNow(name, type);
    }
    [[nodiscard]] bool isOn(const std::wstring& name) const {
        BOOL on = FALSE;
        const auto button = find(name, UIA_ButtonControlTypeId);
        return button && SUCCEEDED(button->get_CurrentIsEnabled(&on)) && on;
    }

    template <typename Pattern, typename Act>
    bool use(const Microsoft::WRL::ComPtr<IUIAutomationElement>& element, PATTERNID id, Act act) const {
        Microsoft::WRL::ComPtr<Pattern> pattern;
        return element && SUCCEEDED(element->GetCurrentPatternAs(id, IID_PPV_ARGS(&pattern))) && pattern && SUCCEEDED(act(*pattern.Get()));
    }
    bool press(const std::wstring& name) const {
        return use<IUIAutomationInvokePattern>(find(name, UIA_ButtonControlTypeId), UIA_InvokePatternId,
                                               [](auto& button) { return button.Invoke(); });
    }
    bool toggle(const std::wstring& name, CONTROLTYPEID type = UIA_ButtonControlTypeId) const {
        return use<IUIAutomationTogglePattern>(find(name, type), UIA_TogglePatternId,
                                               [](auto& button) { return button.Toggle(); });
    }
    bool choose(const std::wstring& frame, bool adds = false) const {
        return use<IUIAutomationSelectionItemPattern>(find(frame, UIA_ListItemControlTypeId), UIA_SelectionItemPatternId,
                                                      [adds](auto& item) { return adds ? item.AddToSelection() : item.Select(); });
    }
    bool write(const std::wstring& box, const std::wstring& words) const {
        return use<IUIAutomationValuePattern>(find(box, UIA_EditControlTypeId), UIA_ValuePatternId, [&](auto& value) {
            const BSTR copy = SysAllocString(words.c_str());
            const HRESULT result = value.SetValue(copy);
            SysFreeString(copy);
            return result;
        });
    }

private:
    Microsoft::WRL::ComPtr<IUIAutomation> automation_;
    Microsoft::WRL::ComPtr<IUIAutomationElement> root_;
};

}  // namespace snip::test
