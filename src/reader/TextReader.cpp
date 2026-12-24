#include "reader/TextReader.h"

#include "win/Com.h"

#include <windows.h>

#include <unknwn.h>

#include <wincodec.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace snip::reader {

namespace {

using winrt::Windows::Media::Ocr::OcrEngine;

// The text of a program is small for a reader that was made for photos of paper.
constexpr double Larger = 2.5;
// With no room around it, the first and last letters are often missed.
constexpr UINT Edge = 24;

// Larger, and on paper with some room around it.
winrt::Windows::Storage::Streams::Buffer prepare(const Image& picture, UINT& width, UINT& height) {
    const double most = OcrEngine::MaxImageDimension();
    const double longest = std::max(picture.width(), picture.height());
    const double factor = std::min(Larger, (most - 2 * Edge) / longest);
    const UINT inner = std::max(1u, static_cast<UINT>(std::lround(picture.width() * factor)));
    const UINT tall = std::max(1u, static_cast<UINT>(std::lround(picture.height() * factor)));
    width = inner + 2 * Edge;
    height = tall + 2 * Edge;

    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WICImagingFactory");
    ComPtr<IWICBitmap> source;
    require(factory->CreateBitmapFromMemory(picture.width(), picture.height(), GUID_WICPixelFormat32bppBGR, static_cast<UINT>(picture.stride()),
                                            static_cast<UINT>(picture.pixels().size()),
                                            reinterpret_cast<BYTE*>(const_cast<std::byte*>(picture.pixels().data())), &source),
            "a bitmap");
    ComPtr<IWICBitmapScaler> scaler;
    require(factory->CreateBitmapScaler(&scaler), "a scaler");
    require(scaler->Initialize(source.Get(), inner, tall, WICBitmapInterpolationModeHighQualityCubic), "a scaler");

    const std::size_t stride = std::size_t{width} * 4;
    winrt::Windows::Storage::Streams::Buffer pixels(static_cast<std::uint32_t>(stride * height));
    pixels.Length(pixels.Capacity());
    // The room has the color of the corner, which is mostly that of the paper.
    std::uint32_t paper = 0;
    std::memcpy(&paper, picture.pixels().data(), sizeof paper);
    auto* const target = reinterpret_cast<std::uint32_t*>(pixels.data());
    std::fill_n(target, std::size_t{width} * height, paper);
    require(scaler->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(stride * (height - Edge) - Edge * 4),
                               reinterpret_cast<BYTE*>(target + std::size_t{width} * Edge + Edge)),
            "making it larger");
    return pixels;
}

// Letters that stand next to each other without a space.
bool standsClose(wchar_t letter) {
    return (letter >= 0x3000 && letter <= 0x30FF) || (letter >= 0x3400 && letter <= 0x9FFF) || (letter >= 0xF900 && letter <= 0xFAFF) ||
           (letter >= 0xFF00 && letter <= 0xFFEF);
}

}  // namespace

std::wstring lineOf(std::span<const std::wstring_view> words) {
    std::wstring line;
    for (const std::wstring_view word : words) {
        if (word.empty()) {
            continue;
        }
        if (!line.empty() && !(standsClose(line.back()) && standsClose(word.front()))) {
            line += L' ';
        }
        line += word;
    }
    return line;
}

bool canRead() noexcept {
    try {
        return OcrEngine::TryCreateFromUserProfileLanguages() != nullptr;
    } catch (...) {
        return false;  // a Windows without it
    }
}

std::wstring textIn(const Image& picture) {
    const auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
    if (!engine || picture.empty()) {
        return {};
    }
    using namespace winrt::Windows::Graphics::Imaging;
    UINT width = 0;
    UINT height = 0;
    const auto pixels = prepare(picture, width, height);
    const auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(pixels, BitmapPixelFormat::Bgra8, static_cast<std::int32_t>(width),
                                                             static_cast<std::int32_t>(height), BitmapAlphaMode::Ignore);
    std::wstring all;
    for (const auto& line : engine.RecognizeAsync(bitmap).get().Lines()) {
        std::vector<winrt::hstring> kept;
        for (const auto& word : line.Words()) {
            kept.push_back(word.Text());
        }
        const std::vector<std::wstring_view> words(kept.begin(), kept.end());
        all += (all.empty() ? L"" : L"\r\n") + lineOf(words);
    }
    return all;
}

}  // namespace snip::reader
