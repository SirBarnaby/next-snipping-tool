#include "core/Card.h"

#include "core/Settings.h"

#include <algorithm>

namespace snip {

void keepWantedButtons(Card& card, const Settings& settings) {
    const bool hasCopy = std::ranges::find(card.offers, Card::Button::Copy, &Card::Offer::button) != card.offers.end();
    std::erase_if(card.offers, [&](const Card::Offer& offer) {
        switch (offer.button) {
            case Card::Button::Pin: return !settings.previewPin;
            case Card::Button::Draw: return !settings.previewDraw;
            case Card::Button::Move: return !settings.previewMove;
            case Card::Button::More: return !settings.previewMore;
            // Those of a GIF that came late stay. There is no other way to get at it.
            case Card::Button::SaveTo:
            case Card::Button::SaveElsewhere: return lookOf(settings) == Look::LikeWindows && !hasCopy;
            default: return false;
        }
    });
}

bool isForItsButtons(const Card& card) noexcept {
    using Button = Card::Button;
    return std::ranges::any_of(card.offers, [](const Card::Offer& offer) {
        return offer.button == Button::ChooseFolder || offer.button == Button::Undo || offer.button == Button::UndoCancel ||
               offer.button == Button::SaveTheseToo || offer.button == Button::EditAgain || offer.button == Button::Copy || offer.button == Button::TakeSnip;
    });
}

}  // namespace snip
