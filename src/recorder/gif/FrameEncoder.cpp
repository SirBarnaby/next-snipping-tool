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

struct ChosenTable {
    ColorTable table;
    bool isExact;
};

void countNewColors(const FrameTask& frame, ColorCounter& counter) {
    counter.clear();
    for (std::uint32_t y = frame.area.top; y < frame.area.bottom; ++y) {
        const auto before = frame.before->row(y);
        const auto wanted = frame.wanted->row(y);
        for (std::uint32_t x = frame.area.left; x < frame.area.right; ++x) {
            if (wanted[x] != before[x]) {
                counter.add(wanted[x]);
            }
        }
    }
}

// A table for this frame alone, if its colors are worth the room it takes.
std::optional<ChosenTable> betterTable(const ColorTable& shared, const ColorCounter& colors) {
    constexpr std::array<std::size_t, 7> Sizes = {255, 127, 63, 31, 15, 7, 3};
    const auto errorOf = [&colors](const ColorTable& table) {
        return NearestColors(table.colors()).errorFor(colors);
    };
    const std::size_t colorCount = colors.entries().size();
    double lowestCost = errorOf(shared) * BytesPerDifference;
    std::optional<ChosenTable> best;
    for (const std::size_t size : Sizes) {
        const bool isLargest = size == ColorTable::MostColors;
        if (!isLargest && (colorCount <= size / 2 || colorCount > ManyColors)) {
            continue;
        }
        const auto room = static_cast<double>(roomForTable(std::min(size, colorCount)));
        if (room >= lowestCost) {
            continue;  // even perfect colors wouldn't make up for the table
        }
        ColorTable table = ColorTable::forColors(colors, size);
        const double error = errorOf(table);
        if (const double cost = room + error * BytesPerDifference; cost < lowestCost) {
            lowestCost = cost;
            best = ChosenTable{std::move(table), error == 0};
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
            distances.between[a + 1][b + 1] = static_cast<std::uint16_t>(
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
        for (std::uint32_t y = 0; y < allRows; ++y) {
            frame_.previousFrame->waitForRows(y + 1);
            if (y >= frame_.area.top && y < frame_.area.bottom) {
                painter.paintRow(y);
            }
            frame_.progress->finishRows(y + 1);
        }
    }

private:
    const FrameTask& frame_;
};

}  // namespace

Bytes encodeFrame(const FrameTask& frame, EncodingThreads::Workspace& workspace) {
    const Turn turn(frame);

    std::optional<ChosenTable> own;
    if (!frame.sharedHasAll) {
        countNewColors(frame, workspace.colors);
        own = betterTable(frame.shared, workspace.colors);
    }
    const ColorTable& table = own ? own->table : frame.shared;
    const bool isExact = own ? own->isExact : frame.sharedHasAll;

    FramePainter painter({*frame.before, *frame.wanted, *frame.shown}, frame.area, table, isExact);
    turn.paintAll(painter);

    Bytes out;
    if (own) {
        putPlace(out, frame.area, table);
    } else {
        putPlace(out, frame.area);
    }
    measureDistances(table, workspace.distances);
    workspace.packer.pack(painter.choices(), workspace.distances, out);
    return out;
}

}  // namespace snip::recorder::gif
