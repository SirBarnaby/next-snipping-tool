#include "recorder/gif/FrameEncoder.h"

#include "recorder/gif/FramePainter.h"
#include "recorder/gif/NearestColors.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace snip::recorder::gif {
namespace {

// How much smaller the file must get for one unit of difference() to be worth it, so a larger
// share gives better colors and larger files. Chosen by eye on six kinds of recordings.
constexpr double BytesPerDifference = 0.02;

// A frame with more colors than this always needs the largest table.
constexpr std::size_t ManyColors = 4096;

// A table for this frame alone, if its colors are worth the room it takes. `nearest` is for the
// shared table, and then for the one returned, or nothing if that has every color.
std::optional<ColorTable> betterTable(const ColorCounter& colors, std::size_t most,
                                      std::optional<NearestColors>& nearest) {
    const std::array<std::size_t, 7> sizes = {most, 127, 63, 31, 15, 7, 3};
    const std::size_t colorCount = colors.entries().size();
    double lowestCost = nearest->errorFor(colors) * BytesPerDifference;
    std::optional<ColorTable> best;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        const std::size_t size = sizes[i];
        const bool isLargest = i == 0;
        if (!isLargest && (size >= most || colorCount <= size / 2 || colorCount > ManyColors)) {
            continue;
        }
        const auto room = static_cast<double>(roomForTable(std::min(size, colorCount)));
        if (room >= lowestCost) {
            continue;  // even perfect colors wouldn't make up for the table
        }
        ColorTable table = ColorTable::forColors(colors, size);
        NearestColors itsNearest(table.colors());
        const double error = itsNearest.errorFor(colors);
        if (const double cost = room + error * BytesPerDifference; cost < lowestCost) {
            lowestCost = cost;
            best = std::move(table);
            nearest.reset();
            if (error > 0) {
                nearest = std::move(itsNearest);
            }
        }
    }
    return best;
}

void measureDistances(const ColorTable& table, ValueDistances& distances) {
    const auto colors = table.colors();
    for (auto& row : distances.between) {
        row.fill(ValueDistances::TooFar);
    }
    for (std::size_t a = 0; a < colors.size(); ++a) {
        for (std::size_t b = 0; b < colors.size(); ++b) {
            distances.between[valueAt(a)][valueAt(b)] = static_cast<std::uint16_t>(
                std::min<int>(difference(colors[a], colors[b]), ValueDistances::TooFar));
        }
    }
}

// Lets the next frame go on even if this one fails, but never before the frames ahead of it.
class Turn {
public:
    explicit Turn(const FrameTask& frame) : frame_(frame) {}
    ~Turn() {
        const std::uint32_t allRows = frame_.wanted->height();
        frame_.previousFrame->waitForRows(allRows);
        frame_.progress->finishRows(allRows);
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;
    Turn(Turn&&) = delete;
    Turn& operator=(Turn&&) = delete;

    void paintAll(FramePainter& painter) const {
        const std::uint32_t allRows = frame_.wanted->height();
        constexpr std::uint32_t Step = 16;  // waking the next thread for each row costs more
        for (std::uint32_t y = 0; y < allRows;) {
            const std::uint32_t end = std::min(y + Step, allRows);
            frame_.previousFrame->waitForRows(end);
            for (; y < end; ++y) {
                if (y >= frame_.area.top && y < frame_.area.bottom) {
                    painter.paintRow(y);
                }
            }
            frame_.progress->finishRows(end);
        }
    }

private:
    const FrameTask& frame_;
};

}  // namespace

Bytes FrameEncoder::encode(const FrameTask& frame) {
    const Turn turn(frame);

    // With one table for all frames, what was worked out about it is still right for the next one.
    const bool hasOnlyTable = frame.most == 0;
    if (hasOnlyTable && !std::ranges::equal(only_, frame.shared.colors())) {
        only_.assign(frame.shared.colors().begin(), frame.shared.colors().end());
        nearestInOnly_.emplace(only_);
        measureDistances(frame.shared, distances_);
    }
    std::optional<NearestColors> itsNearest;
    std::optional<ColorTable> own;
    if (!frame.sharedHasAll && !hasOnlyTable) {
        colors_.clear();
        countNewColors(*frame.before, *frame.wanted, frame.area, colors_);
        itsNearest.emplace(frame.shared.colors());
        own = betterTable(colors_, frame.most, itsNearest);
    }
    const ColorTable& table = own ? *own : frame.shared;
    // Nothing if the table has every new color.
    NearestColors* const nearest = itsNearest ? &*itsNearest : hasOnlyTable && !frame.sharedHasAll ? &*nearestInOnly_ : nullptr;

    FramePainter painter({*frame.before, *frame.wanted, *frame.shown}, frame.area, table, nearest, frame.closeness);
    turn.paintAll(painter);

    Bytes out;
    putPlace(out, frame.area, own ? &table : nullptr);
    if (!hasOnlyTable) {
        only_.clear();
        measureDistances(table, distances_);
    }
    packer_.pack(painter.choices(), distances_, out);
    return out;
}

}  // namespace snip::recorder::gif
