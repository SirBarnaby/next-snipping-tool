#pragma once

#include "Check.h"
#include "OnWindows.h"

#include <windows.h>

#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace snip::test {

// Uses one of our windows with Windows' own controls the way Narrator does. For a thread of its
// own, while that of the window goes on.
class Reader {
public:
    explicit Reader(HWND window) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        HRESULT result = CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_));
        // It can fail for a moment while a PC has much to do.
        const auto reaches = [&] {
            // Asked from the outer window it doesn't get to the controls while that is cloaked.
            const HWND inside = FindWindowExW(window, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
            result = automation_->ElementFromHandle(inside, &root_);
            return SUCCEEDED(result) && root_;
        };
        if (!automation_ || !waitFor(reaches, sleepBriefly, PatienceMs)) {
            std::fprintf(stderr, "Narrator doesn't get to the window: 0x%08lX, and it is %s\n", static_cast<unsigned long>(result),
                         IsWindow(window) ? "there" : "gone");
            root_.Reset();
        }
        CHECK(root_ != nullptr);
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
        Microsoft::WRL::ComPtr<IUIAutomationElement> found;
        if (root_) {  // or the constructor has said so, and waiting wouldn't help
            waitFor([&] { return (found = findNow(name, type)) != nullptr; }, sleepBriefly, PatienceMs);
        }
        return found;
    }
    [[nodiscard]] Microsoft::WRL::ComPtr<IUIAutomationElement> findNow(const std::wstring& name, CONTROLTYPEID type) const {
        if (!root_) {
            return nullptr;
        }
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
        return root_ && waitFor([&] { return !findNow(name, type); }, sleepBriefly, PatienceMs);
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

    // Everything that is written in the window, for when something is wrong.
    [[nodiscard]] std::wstring allWords() const {
        std::wstring all;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> isText;
        Microsoft::WRL::ComPtr<IUIAutomationElementArray> found;
        VARIANT kind{};
        kind.vt = VT_I4;
        kind.lVal = UIA_TextControlTypeId;
        int count = 0;
        if (root_ && SUCCEEDED(automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &isText)) &&
            SUCCEEDED(root_->FindAll(TreeScope_Descendants, isText.Get(), &found)) && found) {
            found->get_Length(&count);
        }
        for (int i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IUIAutomationElement> each;
            BSTR name = nullptr;
            if (SUCCEEDED(found->GetElement(i, &each)) && SUCCEEDED(each->get_CurrentName(&name)) && name) {
                all += L"[" + std::wstring(name) + L"] ";
            }
            SysFreeString(name);
        }
        return all;
    }

    // Does something, and says whether Narrator would have read out these words after it.
    bool hearsAfter(const std::wstring& words, const std::function<bool()>& act) const { return hearsAllAfter({words}, act); }
    // The same for several, which may come so fast that nobody could listen for them one by one.
    bool hearsAllAfter(const std::vector<std::wstring>& words, const std::function<bool()>& act) const {
        Microsoft::WRL::ComPtr<IUIAutomation5> automation;
        const auto ears = Microsoft::WRL::Make<Ears>();
        if (FAILED(automation_.As(&automation)) ||
            FAILED(automation->AddNotificationEventHandler(root_.Get(), TreeScope_Subtree, nullptr, ears.Get()))) {
            return false;
        }
        const auto hasAll = [&] { return std::ranges::all_of(words, [&](const std::wstring& each) { return ears->has(each); }); };
        const bool heard = act() && waitFor(hasAll, sleepBriefly, PatienceMs);
        automation->RemoveNotificationEventHandler(root_.Get(), ears.Get());
        if (!heard) {
            std::fprintf(stderr, "instead of \"%ls\" it heard: %ls\n", words.back().c_str(), ears->all().c_str());
        }
        return heard;
    }

private:
    static constexpr DWORD PatienceMs = Patience;

    // Hears what an app wants to be read out by itself.
    class Ears : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                     IUIAutomationNotificationEventHandler> {
    public:
        HRESULT STDMETHODCALLTYPE HandleNotificationEvent(IUIAutomationElement*, NotificationKind, NotificationProcessing,
                                                          BSTR words, BSTR) override {
            const std::scoped_lock lock(mutex_);
            heard_.emplace_back(words ? words : L"");
            return S_OK;
        }
        [[nodiscard]] bool has(const std::wstring& words) {
            const std::scoped_lock lock(mutex_);
            return std::ranges::find(heard_, words) != heard_.end();
        }
        [[nodiscard]] std::wstring all() {
            const std::scoped_lock lock(mutex_);
            std::wstring all;
            for (const std::wstring& each : heard_) {
                all += L"[" + each + L"] ";
            }
            return all;
        }

    private:
        std::mutex mutex_;
        std::vector<std::wstring> heard_;
    };

    Microsoft::WRL::ComPtr<IUIAutomation> automation_;
    Microsoft::WRL::ComPtr<IUIAutomationElement> root_;
};

// Uses the window as Narrator does. `until` lets that window go on, if it belongs to this thread,
// until something holds, or until it is closed.
template <typename Until>
bool asNarrator(HWND window, Until until, const std::function<bool(const Reader&)>& act) {
    auto done = std::async(std::launch::async, [&] {
        const Reader reader(window);
        return act(reader);
    });
    until([&] { return done.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    return done.get();
}

}  // namespace snip::test
