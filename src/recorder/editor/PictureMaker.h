#pragma once

#include "core/Image.h"
#include "recorder/Clip.h"
#include "recorder/FrameRenderer.h"
#include "recorder/gif/OneFrame.h"
#include "recorder/gif/Palette.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace snip::recorder::editor {

// Makes the pictures that the window shows, on a thread of its own and only while somebody wants
// them. One makes the large picture, another the small ones in the strip.
class PictureMaker {
public:
    // How all of them look.
    struct Look {
        std::shared_ptr<PictureStore> store;
        std::vector<ClipMark> marks;
        View view;
        Extent size;
        // Shows the colors as the GIF has them. Without it they are as recorded.
        std::shared_ptr<const gif::Palette> palette = {};

        friend bool operator==(const Look&, const Look&) = default;
    };
    struct Wanted {
        ClipFrame frame;
        std::optional<ClipFrame> before;  // what is the same as in this one gets painted over
    };
    using Picture = std::shared_ptr<const Image>;

    // What stays the same is painted in this color, as 0x00RRGGBB.
    static constexpr std::uint32_t Unchanged = 0x2EB35F;

    // Keeps that many of those made last. `made` comes on the thread after each picture and must
    // not throw. `prepare` is called there first.
    PictureMaker(std::size_t kept, std::function<void()> made, std::function<void()> prepare = {});
    ~PictureMaker();
    PictureMaker(const PictureMaker&) = delete;
    PictureMaker& operator=(const PictureMaker&) = delete;

    // What shows now, the most urgent first. Whatever was wanted before and isn't made yet is
    // forgotten.
    void want(const Look& look, std::vector<Wanted> pictures);

    // Null if it isn't made yet, or couldn't be.
    [[nodiscard]] Picture find(const Wanted& wanted);
    // The first one that is wanted, or until that is made the one made last. A clip that plays is
    // then a step behind, which is better than nothing.
    [[nodiscard]] Picture latest();

private:
    struct Made {
        Wanted what;
        Picture picture;
        std::uint64_t used = 0;
    };

    void forgetOther(const Look& next);  // than what the next ones look like
    [[nodiscard]] Made* findMade(const Wanted& wanted) noexcept;
    [[nodiscard]] const Wanted* nextToMake() noexcept;
    void work(const std::stop_token& stop);
    void getReadyFor(const Look& look);
    [[nodiscard]] Picture make(const Look& look, const Wanted& wanted);
    void keep(const Wanted& wanted, Picture picture);

    const std::size_t kept_;
    const std::function<void()> made_;

    std::mutex mutex_;  // for everything up to the thread
    std::condition_variable_any wake_;
    Look look_;
    std::vector<Wanted> wanted_;
    std::vector<Made> pictures_;
    Picture latest_;
    std::uint64_t uses_ = 0;

    // Only for the thread.
    Look rendered_;
    std::optional<FrameRenderer> renderer_;
    std::optional<FrameRenderer> before_;
    std::optional<gif::ColorReducer> reducer_;

    std::jthread worker_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder::editor
