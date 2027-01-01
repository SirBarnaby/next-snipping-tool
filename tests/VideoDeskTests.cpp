#include "Check.h"
#include "EditorSamples.h"
#include "recorder/editor/VideoDesk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;

namespace {

struct Desk {
    bool until(std::size_t count) {
        for (int i = 0; i < 10 && ended.size() < count; ++i) {
            for (const auto& what : clock.waitForWork()) {
                what();
            }
        }
        return ended.size() == count;
    }

    TestClock clock;
    std::atomic<bool> mayGoOn = true;
    std::atomic<int> atOnce = 0;
    std::atomic<int> most = 0;
    std::atomic<int> begun = 0;
    std::vector<std::pair<std::wstring, bool>> ended;  // and whether it is there
    VideoDesk videos{[this](const Clip&, const std::wstring& file) {
                         ++begun;
                         most = std::max(most.load(), ++atOnce);
                         while (!mayGoOn) {
                             std::this_thread::sleep_for(1ms);
                         }
                         --atOnce;
                         if (file == L"wrong") {
                             throw std::runtime_error("no room");
                         }
                     },
                     clock.later(), [this](const std::wstring& file, const std::exception_ptr& failure) { ended.emplace_back(file, !failure); }};
};

void savesOneAfterTheOther() {
    Desk desk;
    const Clip clip = recorded();
    desk.videos.save(clip, L"one");
    desk.videos.save(clip, L"wrong");
    desk.videos.save(clip, L"two");
    CHECK(desk.until(3) && desk.most == 1);
    CHECK((desk.ended == std::vector<std::pair<std::wstring, bool>>{{L"one", true}, {L"wrong", false}, {L"two", true}}));
    desk.videos.save(clip, L"three");  // after it had nothing to do
    CHECK(desk.until(4) && desk.ended.back().first == L"three");
}

void dropsWhatIsLeft() {
    std::atomic<int> begun = 0;
    std::atomic<bool> isLeaving = false;
    const auto save = [&](const Clip&, const std::wstring&) {
        ++begun;
        while (!isLeaving) {
            std::this_thread::sleep_for(1ms);
        }
        std::this_thread::sleep_for(20ms);  // so that it is told to stop meanwhile
    };
    {
        VideoDesk videos(save, [](const auto&) {}, [](const auto&, const auto&) {});
        videos.save(recorded(), L"one");
        videos.save(recorded(), L"two");
        while (begun == 0) {
            std::this_thread::sleep_for(1ms);
        }
        isLeaving = true;
    }
    CHECK(begun == 1);
    const Desk unused;  // one that never had anything to do ends at once
}

}  // namespace

int main() {
    savesOneAfterTheOther();
    dropsWhatIsLeft();
    return checkResult();
}
