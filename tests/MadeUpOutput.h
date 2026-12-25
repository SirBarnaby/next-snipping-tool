#pragma once

#include "GifSamples.h"
#include "capture/Screen.h"
#include "core/Image.h"
#include "core/Turn.h"
#include "graphics/Device.h"
#include "win/Clock.h"

#include <windows.h>

#include <dxgi1_2.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// A screen as Windows' Desktop Duplication hands it over, made up in memory. It goes through all of
// our own capture, and nothing of the real screen is read.
namespace snip::test {

// Something new on the screen. All but the pointer is as if the screen weren't turned.
struct OutputFrame {
    std::optional<Image> picture;  // nothing if only the pointer is new
    std::vector<RECT> dirty;
    std::vector<DXGI_OUTDUPL_MOVE_RECT> moves;
    std::optional<POINT> pointer;  // as people see the screen
    bool isPointerVisible = true;
};

// What both of the next two have to answer, and nobody asks.
#define SNIP_TEST_DXGI_OBJECT                                                                        \
    IFACEMETHODIMP SetPrivateData(REFGUID, UINT, const void*) override { return E_NOTIMPL; }         \
    IFACEMETHODIMP SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }  \
    IFACEMETHODIMP GetPrivateData(REFGUID, UINT*, void*) override { return E_NOTIMPL; }              \
    IFACEMETHODIMP GetParent(REFIID, void**) override { return E_NOTIMPL; }

class MadeUpDuplication final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDXGIOutputDuplication> {
public:
    MadeUpDuplication(graphics::Device device, UINT width, UINT height, DXGI_MODE_ROTATION rotation)
        : device_(std::move(device)), width_(width), height_(height), rotation_(rotation),
          surface_(graphics::makeTexture(device_, width, height, false)) {}

    void add(OutputFrame frame) {
        const std::scoped_lock lock(mutex_);
        waiting_.push_back(std::move(frame));
    }
    // The next so many tries to get something from it find that Windows has taken the screen away.
    void lose(int times) {
        const std::scoped_lock lock(mutex_);
        losses_ = times;
    }
    [[nodiscard]] bool isTaken() {
        const std::scoped_lock lock(mutex_);
        return waiting_.empty() && !isLent_;
    }

    IFACEMETHODIMP_(void) GetDesc(DXGI_OUTDUPL_DESC* desc) override {
        *desc = {};
        const bool isOnItsSide = rotation_ == DXGI_MODE_ROTATION_ROTATE90 || rotation_ == DXGI_MODE_ROTATION_ROTATE270;
        desc->ModeDesc.Width = isOnItsSide ? height_ : width_;
        desc->ModeDesc.Height = isOnItsSide ? width_ : height_;
        desc->ModeDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc->Rotation = rotation_;
    }
    IFACEMETHODIMP AcquireNextFrame(UINT, DXGI_OUTDUPL_FRAME_INFO* info, IDXGIResource** resource) override {
        const std::scoped_lock lock(mutex_);
        if (isLent_) {
            return DXGI_ERROR_INVALID_CALL;
        }
        if (losses_ > 0) {
            --losses_;
            return DXGI_ERROR_ACCESS_LOST;
        }
        if (waiting_.empty()) {
            return DXGI_ERROR_WAIT_TIMEOUT;
        }
        lent_ = std::move(waiting_.front());
        waiting_.pop_front();
        isLent_ = true;
        LARGE_INTEGER time{};
        QueryPerformanceCounter(&time);
        *info = {};
        if (lent_.picture) {
            device_.context->UpdateSubresource(surface_.Get(), 0, nullptr, lent_.picture->pixels().data(),
                                               static_cast<UINT>(lent_.picture->stride()), 0);
            info->LastPresentTime = time;
            info->AccumulatedFrames = 1;
            info->TotalMetadataBufferSize = static_cast<UINT>(lent_.dirty.size() * sizeof(RECT) + lent_.moves.size() * sizeof(DXGI_OUTDUPL_MOVE_RECT));
        }
        if (lent_.pointer) {
            info->LastMouseUpdateTime = time;
            info->PointerPosition = {.Position = *lent_.pointer, .Visible = lent_.isPointerVisible};
        }
        return surface_.CopyTo(resource);
    }
    IFACEMETHODIMP GetFrameDirtyRects(UINT size, RECT* rects, UINT* used) override { return give(lent_.dirty, size, rects, used); }
    IFACEMETHODIMP GetFrameMoveRects(UINT size, DXGI_OUTDUPL_MOVE_RECT* rects, UINT* used) override { return give(lent_.moves, size, rects, used); }
    IFACEMETHODIMP GetFramePointerShape(UINT, void*, UINT*, DXGI_OUTDUPL_POINTER_SHAPE_INFO*) override { return E_NOTIMPL; }
    IFACEMETHODIMP MapDesktopSurface(DXGI_MAPPED_RECT*) override { return DXGI_ERROR_UNSUPPORTED; }
    IFACEMETHODIMP UnMapDesktopSurface() override { return E_NOTIMPL; }
    IFACEMETHODIMP ReleaseFrame() override {
        const std::scoped_lock lock(mutex_);
        return std::exchange(isLent_, false) ? S_OK : DXGI_ERROR_INVALID_CALL;
    }
    SNIP_TEST_DXGI_OBJECT

private:
    template <typename Item>
    static HRESULT give(const std::vector<Item>& items, UINT size, Item* into, UINT* used) {
        *used = static_cast<UINT>(items.size() * sizeof(Item));
        if (size < *used) {
            return DXGI_ERROR_MORE_DATA;
        }
        std::ranges::copy(items, into);
        return S_OK;
    }

    graphics::Device device_;
    UINT width_;
    UINT height_;
    DXGI_MODE_ROTATION rotation_;
    ComPtr<ID3D11Texture2D> surface_;
    std::mutex mutex_;
    std::deque<OutputFrame> waiting_;
    OutputFrame lent_;
    bool isLent_ = false;
    int losses_ = 0;
};

class MadeUpOutput final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDXGIOutput1> {
public:
    explicit MadeUpOutput(ComPtr<MadeUpDuplication> duplication) : duplication_(std::move(duplication)) {}

    IFACEMETHODIMP DuplicateOutput(IUnknown*, IDXGIOutputDuplication** duplication) override { return duplication_.CopyTo(duplication); }

    IFACEMETHODIMP GetDesc(DXGI_OUTPUT_DESC*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetDisplayModeList(DXGI_FORMAT, UINT, UINT*, DXGI_MODE_DESC*) override { return E_NOTIMPL; }
    IFACEMETHODIMP FindClosestMatchingMode(const DXGI_MODE_DESC*, DXGI_MODE_DESC*, IUnknown*) override { return E_NOTIMPL; }
    IFACEMETHODIMP WaitForVBlank() override { return E_NOTIMPL; }
    IFACEMETHODIMP TakeOwnership(IUnknown*, BOOL) override { return E_NOTIMPL; }
    IFACEMETHODIMP_(void) ReleaseOwnership() override {}
    IFACEMETHODIMP GetGammaControlCapabilities(DXGI_GAMMA_CONTROL_CAPABILITIES*) override { return E_NOTIMPL; }
    IFACEMETHODIMP SetGammaControl(const DXGI_GAMMA_CONTROL*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetGammaControl(DXGI_GAMMA_CONTROL*) override { return E_NOTIMPL; }
    IFACEMETHODIMP SetDisplaySurface(IDXGISurface*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetDisplaySurfaceData(IDXGISurface*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetFrameStatistics(DXGI_FRAME_STATISTICS*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetDisplayModeList1(DXGI_FORMAT, UINT, UINT*, DXGI_MODE_DESC1*) override { return E_NOTIMPL; }
    IFACEMETHODIMP FindClosestMatchingMode1(const DXGI_MODE_DESC1*, DXGI_MODE_DESC1*, IUnknown*) override { return E_NOTIMPL; }
    IFACEMETHODIMP GetDisplaySurfaceData1(IDXGIResource*) override { return E_NOTIMPL; }
    SNIP_TEST_DXGI_OBJECT

private:
    ComPtr<MadeUpDuplication> duplication_;
};

#undef SNIP_TEST_DXGI_OBJECT

}  // namespace snip::test
