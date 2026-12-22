#include "recorder/gif/FramePainter.h"

#include <algorithm>

namespace snip::recorder::gif {
namespace {

// Differences below are in the units of difference(): 11 is one step in every channel.

// A step between neighbors this small belongs to a gradient, where bands would show.
constexpr int SmoothDetail = 20;

// A small change is cheap as it is, and often the very thing the GIF is about.
constexpr std::size_t SmallChange = 8192;

// Eyes miss far more in a busy place than in a calm one.
constexpr int LeastLeeway = 30;
constexpr int MostLeeway = 1200;
constexpr std::uint16_t leewayFor(int detail) {
    return static_cast<std::uint16_t>(std::min(MostLeeway, LeastLeeway + detail + detail / 2));
}

// Floyd and Steinberg's shares, in sixteenths. Only three quarters of the error is passed on:
// the full amount makes stray dots, and less leaves bands.
constexpr int ErrorShift = 4;
constexpr int RightShare = 7;
constexpr int BelowLeftShare = 3;
constexpr int BelowShare = 5;
constexpr int BelowRightShare = 1;

}  // namespace

FramePainter::FramePainter(Pictures pictures, const Area& area, const ColorTable& table,
                           NearestColors* nearest)
    : pictures_(pictures),
      area_(area),
      table_(table),
      nearest_(nearest),
      errors_(std::size_t{pictures.wanted.width()} + 2),
      nextErrors_(errors_.size()) {
    choices_.resize(std::size_t{area.width()} * area.height());
}

void FramePainter::paintRow(std::uint32_t y) {
    if (nearest_ != nullptr) {
        std::swap(errors_, nextErrors_);
        std::ranges::fill(nextErrors_, Error{});
    }
    const auto before = pictures_.before.row(y);
    const auto wanted = pictures_.wanted.row(y);
    const auto shown = pictures_.shown.row(y);
    const bool mayDiffer = choices_.first.size() >= SmallChange;
    std::size_t place = std::size_t{y - area_.top} * area_.width();
    for (std::uint32_t x = area_.left; x < area_.right; ++x, ++place) {
        Choice choice;
        if (wanted[x] == before[x] || wanted[x] == shown[x]) {
            choice = keep(shown[x]);
        } else if (nearest_ == nullptr) {
            choice = paintExactly(wanted[x], shown[x]);
        } else {
            choice = paintClosely(wanted[x], shown[x], x, y);
        }
        choices_.first[place] = choice.first;
        choices_.second[place] = choice.second;
        choices_.leeway[place] = mayDiffer ? choice.leeway : std::uint16_t{0};
    }
}

FramePainter::Choice FramePainter::keep(Rgb shown) const {
    const auto same = table_.find(shown);
    return {.first = Unchanged, .second = same ? valueAt(*same) : Unchanged};
}

FramePainter::Choice FramePainter::paintExactly(Rgb wanted, Rgb& shown) const {
    shown = wanted;
    const std::uint8_t value = valueAt(table_.find(wanted).value());
    return {.first = value, .second = value};
}

FramePainter::Choice FramePainter::paintClosely(Rgb wanted, Rgb& shown, std::uint32_t x,
                                                 std::uint32_t y) {
    const Detail detail = detailAt(x, y);
    const bool smooth = std::max(detail.across, detail.down) <= SmoothDetail;
    const Rgb target = smooth ? withError(wanted, x) : wanted;

    const std::uint8_t place = nearest_->placeOf(target);
    const Rgb color = nearest_->colorAt(place);
    Choice choice{.first = valueAt(place), .second = valueAt(place)};
    if (shown == color) {
        choice.second = Unchanged;
    } else if (shown != NothingYet && difference(shown, target) <= difference(color, target)) {
        choice = {};  // what is there already is at least as good
    } else {
        shown = color;
    }
    if (choice.first != Unchanged) {
        // An edge is calm on both sides, so the calmer direction decides.
        choice.leeway = leewayFor(std::min(detail.across, detail.down));
    }
    if (smooth) {
        passOnError(target, shown, x);
    }
    return choice;
}

// There is no step across the edge of the picture.
FramePainter::Detail FramePainter::detailAt(std::uint32_t x, std::uint32_t y) const {
    const Picture& wanted = pictures_.wanted;
    const auto row = wanted.row(y);
    const Rgb left = row[x > 0 ? x - 1 : x];
    const Rgb right = row[x + 1 < wanted.width() ? x + 1 : x];
    const Rgb above = wanted.row(y > 0 ? y - 1 : y)[x];
    const Rgb below = wanted.row(y + 1 < wanted.height() ? y + 1 : y)[x];
    return {.across = std::max(difference(row[x], left), difference(row[x], right)),
            .down = std::max(difference(row[x], above), difference(row[x], below))};
}

// The entry for column x is at x + 1, so that both neighbors always exist.
Rgb FramePainter::withError(Rgb color, std::uint32_t x) const {
    const Error& error = errors_[std::size_t{x} + 1];
    const auto shifted = [](int channel, int sixteenths) {
        constexpr int Half = 1 << (ErrorShift - 1);
        return std::clamp(channel + ((sixteenths + Half) >> ErrorShift), 0, 255);
    };
    return makeRgb(shifted(redOf(color), error[0]), shifted(greenOf(color), error[1]),
                   shifted(blueOf(color), error[2]));
}

void FramePainter::passOnError(Rgb target, Rgb result, std::uint32_t x) {
    const Error error = {redOf(target) - redOf(result), greenOf(target) - greenOf(result),
                         blueOf(target) - blueOf(result)};
    const std::size_t column = std::size_t{x} + 1;
    for (std::size_t channel = 0; channel < error.size(); ++channel) {
        const int passedOn = error[channel] * 3 / 4;
        errors_[column + 1][channel] += passedOn * RightShare;
        nextErrors_[column - 1][channel] += passedOn * BelowLeftShare;
        nextErrors_[column][channel] += passedOn * BelowShare;
        nextErrors_[column + 1][channel] += passedOn * BelowRightShare;
    }
}

}  // namespace snip::recorder::gif
