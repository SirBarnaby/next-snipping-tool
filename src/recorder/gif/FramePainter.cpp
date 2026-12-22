#include "recorder/gif/FramePainter.h"

#include <algorithm>
#include <span>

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

constexpr std::uint8_t valueAt(std::uint8_t place) noexcept {
    return static_cast<std::uint8_t>(place + 1);
}

}  // namespace

FramePainter::FramePainter(Pictures pictures, const Area& area, const ColorTable& table, bool exact)
    : pictures_(pictures),
      area_(area),
      table_(table),
      exact_(exact),
      nearest_(table.colors()),
      leftSteps_(std::size_t{pictures.wanted.width()} + 1),
      upSteps_(leftSteps_.size()),
      downSteps_(leftSteps_.size()),
      errors_(std::size_t{pictures.wanted.width()} + 2),
      nextErrors_(errors_.size()) {
    choices_.resize(std::size_t{area.width()} * area.height());
}

void FramePainter::paintRow(std::uint32_t y) {
    if (!exact_) {
        measureSteps(y);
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
        } else if (exact_) {
            choice = paintExactly(wanted[x], shown[x]);
        } else {
            choice = paintClosely(wanted[x], shown[x], x);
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

FramePainter::Choice FramePainter::paintClosely(Rgb wanted, Rgb& shown, std::uint32_t x) {
    const Detail detail = detailAt(x);
    const bool smooth = std::max(detail.across, detail.down) <= SmoothDetail;
    const Rgb target = smooth ? withError(wanted, x) : wanted;

    const std::uint8_t place = nearest_.placeOf(target);
    const Rgb color = nearest_.colorAt(place);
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

FramePainter::Detail FramePainter::detailAt(std::uint32_t x) const {
    return {.across = std::max(leftSteps_[x], leftSteps_[std::size_t{x} + 1]),
            .down = std::max(upSteps_[x], downSteps_[x])};
}

// Rows come one after the other, so the steps up are the steps down from the row before.
void FramePainter::measureSteps(std::uint32_t y) {
    const auto row = pictures_.wanted.row(y);
    const auto measure = [this, row](std::vector<int>& steps, std::span<const Rgb> other) {
        for (std::uint32_t x = area_.left; x < area_.right; ++x) {
            steps[x] = difference(row[x], other[x]);
        }
    };
    if (y > area_.top) {
        std::swap(upSteps_, downSteps_);
    } else if (y > 0) {
        measure(upSteps_, pictures_.wanted.row(y - 1));
    }
    if (y + 1 < pictures_.wanted.height()) {
        measure(downSteps_, pictures_.wanted.row(y + 1));
    } else {
        std::ranges::fill(downSteps_, 0);
    }
    const std::uint32_t end = std::min(area_.right + 1, pictures_.wanted.width());
    for (std::uint32_t x = std::max(area_.left, 1U); x < end; ++x) {
        leftSteps_[x] = difference(row[x], row[x - 1]);
    }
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
