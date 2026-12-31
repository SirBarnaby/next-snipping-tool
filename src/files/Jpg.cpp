#include "files/Jpg.h"

#include "files/WicPacker.h"

namespace snip::files {

std::vector<std::byte> toJpg(const Image& image) {
    constexpr float Quality = 0.9F;
    const auto pack = [](const Image& opaque) {
        return packWith(GUID_ContainerFormatJpeg, opaque, [](IPropertyBag2& options) {
            setOption(options, L"ImageQuality", VT_R4, [](VARIANT& value) { value.fltVal = Quality; });
            // Usually four pixels share a color, which blurs small text that isn't gray.
            setOption(options, L"JpegYCrCbSubsampling", VT_UI1, [](VARIANT& value) { value.bVal = WICJpegYCrCbSubsampling444; });
        });
    };
    return image.isOpaque() ? pack(image) : pack(onWhite(image));
}

}  // namespace snip::files
