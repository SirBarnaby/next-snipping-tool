#include "ui/WindowAutomation.h"

#include "win/Com.h"

#include <ole2.h>
#include <uiautomation.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

namespace snip::ui {
namespace {

using Item = WindowAutomation::Item;
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

// What all answers come from. It outlives the bar as long as anybody still asks.
class Facts {
public:
    Facts(HWND window, UINT pressMessage, std::wstring name)
        : pressMessage_(pressMessage), name_(std::move(name)), window_(window) {}

    [[nodiscard]] HWND window() const {
        const std::scoped_lock lock(mutex_);
        return window_;
    }
    [[nodiscard]] UINT pressMessage() const noexcept { return pressMessage_; }
    [[nodiscard]] const std::wstring& name() const noexcept { return name_; }
    [[nodiscard]] std::vector<Item> items() const {
        const std::scoped_lock lock(mutex_);
        return items_;
    }
    [[nodiscard]] std::optional<Item> item(std::size_t place) const {
        const std::scoped_lock lock(mutex_);
        return window_ && place < items_.size() ? std::optional(items_[place]) : std::nullopt;
    }
    std::vector<Item> exchange(std::vector<Item> items) {
        const std::scoped_lock lock(mutex_);
        return std::exchange(items_, std::move(items));
    }
    void close() {
        const std::scoped_lock lock(mutex_);
        window_ = nullptr;
    }

private:
    const UINT pressMessage_;
    const std::wstring name_;
    mutable std::mutex mutex_;
    HWND window_;
    std::vector<Item> items_;
};

VARIANT textVariant(std::wstring_view words) {
    VARIANT value{};
    value.vt = VT_BSTR;
    value.bstrVal = SysAllocStringLen(words.data(), static_cast<UINT>(words.size()));
    return value;
}
VARIANT numberVariant(long number) {
    VARIANT value{};
    value.vt = VT_I4;
    value.lVal = number;
    return value;
}
VARIANT truthVariant(bool truth) {
    VARIANT value{};
    value.vt = VT_BOOL;
    value.boolVal = truth ? VARIANT_TRUE : VARIANT_FALSE;
    return value;
}

UiaRect onScreen(HWND window, const Rect& place) {
    POINT corner{place.left, place.top};
    ClientToScreen(window, &corner);
    return {static_cast<double>(corner.x), static_cast<double>(corner.y), static_cast<double>(place.width()),
            static_cast<double>(place.height())};
}

// Nothing is a right answer too, such as for what comes after the last item.
template <typename From, typename Interface>
HRESULT give(const ComPtr<From>& from, Interface** result) {
    *result = nullptr;
    return from ? from.CopyTo(result) : S_OK;
}

class Bar;

// One item. Knows only its place among the items, so it is right after they change.
class Element final
    : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple, IRawElementProviderFragment,
                          IInvokeProvider, IToggleProvider, IValueProvider> {
public:
    Element(std::shared_ptr<Facts> facts, ComPtr<Bar> bar, std::size_t place);
    ~Element() override;

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* result) override {
        *result = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID pattern, IUnknown** result) override {
        *result = nullptr;
        const auto item = facts_->item(place_);
        if (!item) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (pattern == UIA_InvokePatternId && item->isButton) {
            return QueryInterface(__uuidof(IInvokeProvider), reinterpret_cast<void**>(result));
        }
        if (pattern == UIA_TogglePatternId && item->isButton && item->isChosen) {
            return QueryInterface(__uuidof(IToggleProvider), reinterpret_cast<void**>(result));
        }
        if (pattern == UIA_ValuePatternId && !item->value.empty()) {
            return QueryInterface(__uuidof(IValueProvider), reinterpret_cast<void**>(result));
        }
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* result) override {
        *result = {};
        const auto item = facts_->item(place_);
        if (!item) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        switch (property) {
            case UIA_ControlTypePropertyId:
                *result = numberVariant(item->isButton ? UIA_ButtonControlTypeId : UIA_TextControlTypeId);
                break;
            case UIA_NamePropertyId:
                *result = textVariant(item->name);
                break;
            case UIA_IsEnabledPropertyId:
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId:
                *result = truthVariant(true);
                break;
            case UIA_IsKeyboardFocusablePropertyId:
                *result = truthVariant(false);
                break;
            default:
                break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** result) override {
        *result = nullptr;
        return S_OK;
    }

    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** result) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** result) override {
        *result = SafeArrayCreateVector(VT_I4, 0, 2);
        if (!*result) {
            return E_OUTOFMEMORY;
        }
        long index = 0;
        int part = UiaAppendRuntimeId;
        SafeArrayPutElement(*result, &index, &part);
        index = 1;
        part = static_cast<int>(place_) + 1;
        SafeArrayPutElement(*result, &index, &part);
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* result) override {
        *result = {};
        const auto item = facts_->item(place_);
        const HWND window = facts_->window();
        if (!item || !window) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        *result = onScreen(window, item->place);
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** result) override {
        *result = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override { return S_OK; }  // none of these windows takes the keyboard
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** result) override;

    // Returns before anything happens, as it should, because the bar may go in there.
    IFACEMETHODIMP Invoke() override {
        const HWND window = facts_->window();
        return window && PostMessageW(window, facts_->pressMessage(), place_, 0) ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    IFACEMETHODIMP Toggle() override { return Invoke(); }
    IFACEMETHODIMP get_ToggleState(ToggleState* result) override {
        const auto item = facts_->item(place_);
        *result = item && item->isChosen ? ToggleState_On : ToggleState_Off;
        return item ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }

    IFACEMETHODIMP SetValue(LPCWSTR) override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_Value(BSTR* result) override {
        const auto item = facts_->item(place_);
        *result = item ? textVariant(item->value).bstrVal : nullptr;
        return item ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    IFACEMETHODIMP get_IsReadOnly(BOOL* result) override {
        *result = TRUE;
        return S_OK;
    }

private:
    std::shared_ptr<Facts> facts_;
    ComPtr<Bar> bar_;
    std::size_t place_;
};

// The bar itself, with the items as its children.
class Bar final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple,
                                      IRawElementProviderFragment, IRawElementProviderFragmentRoot> {
public:
    explicit Bar(std::shared_ptr<Facts> facts) : facts_(std::move(facts)) {}

    // Null if there is no such item.
    [[nodiscard]] ComPtr<Element> element(std::size_t place) {
        return facts_->item(place) ? Make<Element>(facts_, ComPtr<Bar>(this), place) : nullptr;
    }
    [[nodiscard]] std::size_t count() const { return facts_->items().size(); }

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* result) override {
        *result = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID, IUnknown** result) override {
        *result = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* result) override {
        *result = {};
        if (property == UIA_ControlTypePropertyId) {
            *result = numberVariant(UIA_ToolBarControlTypeId);
        } else if (property == UIA_NamePropertyId) {
            *result = textVariant(facts_->name());
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** result) override {
        *result = nullptr;
        const HWND window = facts_->window();
        return window ? UiaHostProviderFromHwnd(window, result) : UIA_E_ELEMENTNOTAVAILABLE;
    }

    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** result) override {
        *result = nullptr;
        if (direction == NavigateDirection_FirstChild) {
            return give(element(0), result);
        }
        if (const std::size_t items = count(); direction == NavigateDirection_LastChild && items > 0) {
            return give(element(items - 1), result);
        }
        return S_OK;  // Windows knows what is around the window
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** result) override {
        *result = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* result) override {
        *result = {};
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** result) override {
        *result = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** result) override {
        return QueryInterface(__uuidof(IRawElementProviderFragmentRoot), reinterpret_cast<void**>(result));
    }

    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** result) override {
        *result = nullptr;
        const HWND window = facts_->window();
        if (!window) {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        POINT place{static_cast<LONG>(x), static_cast<LONG>(y)};
        ScreenToClient(window, &place);
        const std::vector<Item> items = facts_->items();
        const auto under = std::ranges::find_if(
            items, [&](const Item& item) { return item.place.contains(Point{place.x, place.y}); });
        return under == items.end() ? S_OK
                                    : give(element(static_cast<std::size_t>(under - items.begin())), result);
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** result) override {
        *result = nullptr;
        return S_OK;
    }

private:
    std::shared_ptr<Facts> facts_;
};

Element::Element(std::shared_ptr<Facts> facts, ComPtr<Bar> bar, std::size_t place)
    : facts_(std::move(facts)), bar_(std::move(bar)), place_(place) {}
Element::~Element() = default;

IFACEMETHODIMP Element::Navigate(NavigateDirection direction, IRawElementProviderFragment** result) {
    *result = nullptr;
    switch (direction) {
        case NavigateDirection_Parent:
            return bar_.CopyTo(result);
        case NavigateDirection_NextSibling:
            return give(bar_->element(place_ + 1), result);
        case NavigateDirection_PreviousSibling:
            return place_ == 0 ? S_OK : give(bar_->element(place_ - 1), result);
        default:
            return S_OK;
    }
}

IFACEMETHODIMP Element::get_FragmentRoot(IRawElementProviderFragmentRoot** result) { return bar_.CopyTo(result); }

}  // namespace

struct WindowAutomation::Parts {
    std::shared_ptr<Facts> facts;
    ComPtr<Bar> bar;
    HWND window;
};

WindowAutomation::WindowAutomation(HWND window, UINT pressMessage, std::wstring name) {
    auto facts = std::make_shared<Facts>(window, pressMessage, std::move(name));
    auto bar = Make<Bar>(facts);
    parts_ = std::make_unique<Parts>(Parts{.facts = std::move(facts), .bar = std::move(bar), .window = window});
}

WindowAutomation::~WindowAutomation() {
    parts_->facts->close();
    // Tells Windows that nobody answers for this window any more.
    UiaReturnRawElementProvider(parts_->window, 0, 0, nullptr);
    UiaDisconnectProvider(parts_->bar.Get());
}

LRESULT WindowAutomation::answer(WPARAM first, LPARAM second) const {
    return UiaReturnRawElementProvider(parts_->window, first, second, parts_->bar.Get());
}

// The numbers change all the time and are never announced.
void WindowAutomation::update(std::vector<Item> items) {
    const std::vector<Item> before = parts_->facts->exchange(items);
    if (!UiaClientsAreListening()) {
        return;
    }
    if (before.size() != items.size()) {
        UiaRaiseStructureChangedEvent(parts_->bar.Get(), StructureChangeType_ChildrenInvalidated, nullptr, 0);
        return;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (before[i].name != items[i].name) {
            VARIANT was = textVariant(before[i].name);
            VARIANT is = textVariant(items[i].name);
            UiaRaiseAutomationPropertyChangedEvent(parts_->bar->element(i).Get(), UIA_NamePropertyId, was, is);
            VariantClear(&was);
            VariantClear(&is);
        }
    }
}

void WindowAutomation::say(std::wstring_view words) const {
    if (UiaClientsAreListening()) {
        VARIANT line = textVariant(words);
        VARIANT activity = textVariant(L"snipping");
        UiaRaiseNotificationEvent(parts_->bar.Get(), NotificationKind_ActionCompleted,
                                  NotificationProcessing_ImportantMostRecent, line.bstrVal, activity.bstrVal);
        VariantClear(&activity);
        VariantClear(&line);
    }
}

}  // namespace snip::ui
