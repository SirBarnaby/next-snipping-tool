#pragma once

#include "win/Com.h"

#include <windows.h>

#include <objbase.h>
#include <uiautomation.h>

#include <future>
#include <string>
#include <utility>
#include <vector>

// What Narrator finds in a window that we draw ourselves, and pressing a button there as it does.
namespace snip::test {

namespace detail {

// On a thread of its own, because the window has to answer meanwhile.
template <typename Act>
void withChildrenOf(HWND window, Act act) {
    std::async(std::launch::async, [&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            ComPtr<IUIAutomation> automation;
            ComPtr<IUIAutomationElement> root;
            ComPtr<IUIAutomationTreeWalker> walker;
            ComPtr<IUIAutomationElement> child;
            if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) &&
                SUCCEEDED(automation->ElementFromHandle(window, &root)) && SUCCEEDED(automation->get_RawViewWalker(&walker))) {
                walker->GetFirstChildElement(root.Get(), &child);
                while (child) {
                    act(*child.Get());
                    ComPtr<IUIAutomationElement> next;
                    walker->GetNextSiblingElement(child.Get(), &next);
                    child = std::move(next);
                }
            }
        }
        CoUninitialize();
    }).get();
}

inline std::wstring nameOf(IUIAutomationElement& element) {
    BSTR name = nullptr;
    element.get_CurrentName(&name);
    std::wstring words(name ? name : L"");
    SysFreeString(name);
    return words;
}

}  // namespace detail

// The names of everything in it, from left to right.
[[nodiscard]] inline std::vector<std::wstring> namesIn(HWND window) {
    std::vector<std::wstring> names;
    detail::withChildrenOf(window, [&](IUIAutomationElement& element) { names.push_back(detail::nameOf(element)); });
    return names;
}

inline bool pressIn(HWND window, const std::wstring& name) {
    bool isPressed = false;
    detail::withChildrenOf(window, [&](IUIAutomationElement& element) {
        ComPtr<IUIAutomationInvokePattern> button;
        if (!isPressed && detail::nameOf(element) == name &&
            SUCCEEDED(element.GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&button))) && button) {
            isPressed = SUCCEEDED(button->Invoke());
        }
    });
    return isPressed;
}

}  // namespace snip::test
