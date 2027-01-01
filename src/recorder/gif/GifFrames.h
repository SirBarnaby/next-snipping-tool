#pragma once

#include "core/Image.h"
#include "recorder/Hundredths.h"
#include "win/Com.h"

#include <wincodec.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// The frames of a finished GIF, read with Windows' own decoder. Only one is in memory, so a long
// GIF takes no more than a short one. The file can be anything and may be damaged. It can be moved
// or deleted meanwhile. For one thread, on which COM is initialized.
class GifFrames {
public:
    // Throws std::system_error if Windows can't read it as a GIF, and std::runtime_error if it is
    // one that nobody can show, such as one that is much too large.
    explicit GifFrames(const std::filesystem::path& file);
    // The same from memory, which has to stay.
    explicit GifFrames(std::span<const std::byte> file);

    // How long each frame shows. Never empty. As in browsers, too short a time is a tenth of a second.
    [[nodiscard]] const std::vector<Hundredths>& delays() const noexcept { return delays_; }

    // The whole picture while that frame shows, until the next call. Quick for the frame after the
    // last one, and slow for one before it, because each is drawn over those before. A damaged
    // frame leaves the picture as it was.
    [[nodiscard]] const Image& picture(std::size_t frame);
    // Whether there was such a one so far.
    [[nodiscard]] bool isDamaged() const noexcept { return isDamaged_; }

private:
    struct Place {
        std::uint32_t left = 0;
        std::uint32_t top = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };
    enum class Afterwards { Stays, IsCleared, GoesBack };

    void open(IStream& stream);
    [[nodiscard]] bool draw(std::size_t frame);  // false if it is damaged
    void leave();
    [[nodiscard]] bool readPixels(IWICBitmapFrameDecode& frame, const Place& place);

    ComPtr<IWICImagingFactory> factory_;
    ComPtr<IWICBitmapDecoder> decoder_;
    std::vector<Hundredths> delays_;

    Image picture_;
    std::size_t drawn_ = 0;  // how many frames are in it
    bool isDamaged_ = false;
    // What becomes of the last one when its time is over.
    Afterwards afterwards_ = Afterwards::Stays;
    Place place_;
    Image before_;
    std::vector<std::uint32_t> pixels_;
};

// Whether it has more than one. False if it is no GIF.
[[nodiscard]] bool isMoving(const std::filesystem::path& file) noexcept;

}  // namespace snip::recorder::gif
