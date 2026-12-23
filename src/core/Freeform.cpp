#include "core/Freeform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace snip {

namespace {

constexpr int Lines = 4;  // looked at in each row of pixels, for a smooth edge

struct Edge {
    float top;
    float bottom;
    float x;      // where it is at the top
    float slope;  // how far it goes to the right for each row
};

std::vector<Edge> edgesOf(std::span<const Point> line, const Rect& area) {
    std::vector<Edge> edges;
    edges.reserve(line.size());
    for (std::size_t i = 0; i < line.size(); ++i) {
        // Through the middle of the pixels that the pointer was on.
        const Point& from = line[i];
        const Point& to = line[(i + 1) % line.size()];
        const float x1 = static_cast<float>(from.x - area.left) + 0.5f;
        const float y1 = static_cast<float>(from.y - area.top) + 0.5f;
        const float x2 = static_cast<float>(to.x - area.left) + 0.5f;
        const float y2 = static_cast<float>(to.y - area.top) + 0.5f;
        if (y1 != y2) {
            const float slope = (x2 - x1) / (y2 - y1);
            edges.push_back(y1 < y2 ? Edge{y1, y2, x1, slope} : Edge{y2, y1, x2, slope});
        }
    }
    std::ranges::sort(edges, {}, &Edge::top);
    return edges;
}

// Adds how much of each pixel lies between two places in a row.
void cover(std::vector<float>& row, float from, float to) {
    from = std::clamp(from, 0.0f, static_cast<float>(row.size()));
    to = std::clamp(to, 0.0f, static_cast<float>(row.size()));
    if (to <= from) {
        return;
    }
    const auto first = static_cast<std::size_t>(from);
    const auto last = std::min(static_cast<std::size_t>(to), row.size() - 1);
    if (first == last) {
        row[first] += to - from;
        return;
    }
    row[first] += static_cast<float>(first + 1) - from;
    for (std::size_t x = first + 1; x < last; ++x) {
        row[x] += 1.0f;
    }
    row[last] += to - static_cast<float>(last);
}

}  // namespace

Image cutOut(const Image& picture, const Rect& area, std::span<const Point> line) {
    Image result = picture;
    const std::vector<Edge> edges = edgesOf(line, area);
    std::vector<float> row(picture.width());
    std::vector<const Edge*> active;
    std::vector<float> crossings;
    std::size_t next = 0;
    std::byte* pixels = result.pixels().data();
    for (std::uint32_t y = 0; y < picture.height(); ++y, pixels += result.stride()) {
        std::ranges::fill(row, 0.0f);
        const float end = static_cast<float>(y + 1);
        for (; next < edges.size() && edges[next].top < end; ++next) {
            active.push_back(&edges[next]);
        }
        std::erase_if(active, [&](const Edge* edge) { return edge->bottom <= static_cast<float>(y); });
        for (int i = 0; i < Lines; ++i) {
            const float at = static_cast<float>(y) + (static_cast<float>(i) + 0.5f) / Lines;
            crossings.clear();
            for (const Edge* const edge : active) {
                if (edge->top <= at && at < edge->bottom) {
                    crossings.push_back(edge->x + (at - edge->top) * edge->slope);
                }
            }
            // Inside is between the first and the second place where the line is crossed, and so on.
            std::ranges::sort(crossings);
            for (std::size_t c = 0; c + 1 < crossings.size(); c += 2) {
                cover(row, crossings[c], crossings[c + 1]);
            }
        }
        for (std::size_t x = 0; x < row.size(); ++x) {
            const float part = std::min(row[x] / Lines, 1.0f);
            const auto alpha = static_cast<std::uint32_t>(part * 255.0f + 0.5f);
            std::uint32_t pixel = 0;
            std::memcpy(&pixel, pixels + x * 4, sizeof pixel);
            // Nothing of what was outside stays in the file.
            pixel = alpha == 0 ? 0 : (pixel & 0x00FFFFFF) | alpha << 24;
            std::memcpy(pixels + x * 4, &pixel, sizeof pixel);
        }
    }
    return result;
}

}  // namespace snip
