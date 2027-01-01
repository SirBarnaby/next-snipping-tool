// A logo that is put on a snip or a GIF: where it comes, how large, and how much of it is kept.

#include "Check.h"
#include "editing/AddedPicture.h"

#include <cstddef>

using namespace snip;
using editing::addedPicture;
using marks::Photo;

namespace {

constexpr Rect Page{100, 50, 500, 250};

const Photo& photoIn(const marks::Mark& mark) { return std::get<Photo>(mark.what); }

void comesInTheMiddle() {
    const marks::Mark logo = addedPicture(Image(100, 40), Page);
    CHECK((photoIn(logo).place == Rect{250, 130, 350, 170}) && photoIn(logo).turns == 0);
    CHECK(photoIn(logo).picture->width() == 100 && photoIn(logo).picture->height() == 40 && logo.style.opacity == 100);
    CHECK((photoIn(addedPicture(Image(400, 200), Page)).place == Page));  // it just has room
}

void getsSmallerIfThereIsNoRoom() {
    const marks::Mark wide = addedPicture(Image(800, 200), Page);
    CHECK((photoIn(wide).place == Rect{150, 112, 450, 187}));  // three quarters of the width
    CHECK(photoIn(wide).picture->width() == 800);              // it still covers all of the page when it gets larger
    const marks::Mark photo = addedPicture(Image(4000, 3000), Page);
    CHECK((photoIn(photo).place == Rect{200, 75, 400, 225}));
    CHECK(photoIn(photo).picture->width() == 400 && photoIn(photo).picture->height() == 300);
    // Nothing would be left of a very thin one.
    const marks::Mark thin = addedPicture(Image(4000, 1), Page);
    CHECK(photoIn(thin).place.width() == 300 && photoIn(thin).place.height() == 1 && photoIn(thin).picture->height() == 1);
}

void keepsWhatIsSeeThrough() {
    Image half(2000, 1000);
    for (std::size_t i = 0; i < half.pixels().size(); ++i) {
        half.pixels()[i] = i % 4 == 3 ? std::byte{128} : std::byte{200};
    }
    const marks::Mark mark = addedPicture(std::move(half), Page);
    const auto pixel = photoIn(mark).picture->row(50).subspan(400, 4);
    CHECK(photoIn(mark).picture->width() == 400 && pixel[3] == std::byte{128} && pixel[0] == std::byte{100});
}

}  // namespace

int main() {
    comesInTheMiddle();
    getsSmallerIfThereIsNoRoom();
    keepsWhatIsSeeThrough();
    return test::checkResult();
}
