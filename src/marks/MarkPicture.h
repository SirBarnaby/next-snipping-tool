#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace snip::marks {

// What one mark looks like, ready to be laid over any number of pictures, on any thread. It keeps only what
// is painted, in runs of one color, so that a thin box around a whole screen takes next to nothing.
class MarkPicture {
public:
    // Nothing at all.
    MarkPicture() = default;
    // `painted` has its upper left corner there, with the colors multiplied by their alpha. With a color for a
    // highlighter only how much is covered counts, and nothing under it stays brighter than that color.
    MarkPicture(Point at, const Image& painted, std::optional<std::uint32_t> highlighter = std::nullopt);

    [[nodiscard]] const Rect& place() const noexcept { return place_; }  // without anything empty around it
    [[nodiscard]] std::size_t bytes() const noexcept { return runs_.size() * sizeof(Run) + rows_.size() * sizeof(rows_[0]); }

    // Onto a picture whose upper left corner is at `origin`, but only inside `part`. Both places are where
    // place() is. The picture keeps its alpha.
    void draw(Image& picture, Point origin, const Rect& part) const;
    // The same onto one that is see-through in some places, with its colors multiplied by their alpha. A
    // highlighter shows there as on white paper.
    void drawSeeThrough(Image& picture, Point origin, const Rect& part) const;

    friend bool operator==(const MarkPicture&, const MarkPicture&) = default;

    // For keeping it as a list of bytes.
    struct Run {
        std::uint16_t left = 0;  // from the left edge of place()
        std::uint16_t width = 0;
        std::uint32_t color = 0;  // 0xAARRGGBB. For a highlighter it isn't multiplied by its alpha

        friend bool operator==(const Run&, const Run&) = default;
    };
    // Throws std::invalid_argument if they make no picture.
    MarkPicture(const Rect& place, bool isHighlighter, std::vector<std::uint32_t> rows, std::vector<Run> runs);
    [[nodiscard]] bool isHighlighter() const noexcept { return isHighlighter_; }
    [[nodiscard]] const std::vector<std::uint32_t>& rows() const noexcept { return rows_; }  // where each row ends in runs()
    [[nodiscard]] const std::vector<Run>& runs() const noexcept { return runs_; }

private:
    using Lay = void (*)(std::span<std::byte> pixels, std::uint32_t color, bool isHighlighter) noexcept;
    void draw(Image& picture, Point origin, const Rect& part, Lay how) const;

    Rect place_;
    bool isHighlighter_ = false;
    std::vector<std::uint32_t> rows_;
    std::vector<Run> runs_;
};

}  // namespace snip::marks
