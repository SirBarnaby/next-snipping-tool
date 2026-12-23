#include "core/Card.h"

#include "core/Settings.h"

namespace snip {

void keepWantedButtons(Card& card, const Settings& settings) {
    std::erase_if(card.offers, [&](const Card::Offer& offer) {
        switch (offer.button) {
            case Card::Button::Pin: return !settings.previewPin;
            case Card::Button::Draw: return !settings.previewDraw;
            case Card::Button::Move: return !settings.previewMove;
            case Card::Button::SaveTo: return lookOf(settings) == Look::LikeWindows;
            default: return false;
        }
    });
}

}  // namespace snip
