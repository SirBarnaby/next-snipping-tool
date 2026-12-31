#pragma once

#include "recorder/Clip.h"
#include "recorder/Hundredths.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"
#include "recorder/RecordingControl.h"
#include "recorder/RecordingPipeline.h"
#include "recorder/Tiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

namespace snip::recorder {

// Records what it is shown. Pictures are read on a thread of its own, because whoever shows the
// screen must not wait for that. Any thread can call it.
class Recorder {
public:
    using Time = RecordingControl::Time;
    using Moment = RecordingControl::Moment;

    // Brings these tiles of the recorded area into memory. They have room already. Can throw NotShown.
    using ReadPicture = std::function<void(Patch& tiles)>;
    // The screen shows something else for a moment, as while Windows asks for an administrator. Nothing of
    // that is recorded, and the picture before it shows for longer.
    class NotShown final : public std::exception {
    public:
        [[nodiscard]] const char* what() const noexcept override { return "the desktop isn't shown"; }
    };
    // What is new in the recorded area.
    struct News {
        TileSet tiles;  // that may be different since the look before
        ReadPicture read;
    };

    struct Setup {
        std::shared_ptr<PictureStore> store;  // has the size of the recorded area
        bool showsPointer = true;
        Hundredths step{0};
        Time redraw{0};
        std::function<Moment()> now;
        std::function<void()> prepareWriting;  // see RecordingPipeline
        std::function<void()> prepareKeeping = {};  // the same on the threads that read and keep the pictures
        std::function<void(std::chrono::nanoseconds took)> stored = {};  // see RecordingEvents
    };

    // What it reports, on whatever thread it happens, so the recorder must not be destroyed in
    // there.
    struct Events {
        // It is over without stop() or cancel(). Comes before the other two.
        std::function<void(RecordingEnd reason)> ended;
        std::function<void(Clip clip, std::exception_ptr failure)> kept;  // see RecordingEvents
        std::function<void(std::exception_ptr failure)> written;
    };

    // How well it kept up, for the log and for measuring.
    struct Effort {
        int frames = 0;  // handed on to be kept
        int read = 0;    // those with a picture
        int leftOut = 0;  // because a newer one came before there was time for it, or see NotShown
        Time reading{0};  // all together
        Time longestRead{0};
    };

    // What the person sees of it while it goes on.
    struct Progress {
        Hundredths length{0};     // of the GIF so far
        int frames = 0;           // in it
        int framesPerSecond = 0;  // of late. What doesn't change needs none
    };

    // What came of rescue().
    enum class Rescue {
        Complete,    // the GIF is whole
        Unfinished,  // it took too long or failed. finishGif() can still make a GIF of the file
        Nothing,     // there is nothing to rescue: canceled, or no frame came
    };

    // Keeps using the sink and threads until it is destroyed. After that nothing is reported.
    Recorder(Setup setup, gif::GifSink& sink, gif::EncodingThreads& threads, Events events);
    // Waits for a rescue() that is still going on, and cuts it short.
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    // One look at the screen. `appeared` is when the recorded area began to look like this, or
    // nothing if only something else changed, and then there are no news. Quick, whatever reading
    // takes. The first picture is always read as a whole.
    void look(std::optional<Time> appeared, const PointerPlace& pointer, News news);
    [[nodiscard]] Time nextLook(Time now);
    void lose();
    // From now on the looks are at another screen.
    void setRedraw(Time redraw);

    void pause(Time pressed);
    void resume();
    void stop(Time pressed);
    void cancel(Time pressed);
    // Finishes a canceled recording, exactly as stop() would have.
    void takeBackCancel();
    void endUnseen(RecordingEnd reason);
    void fail(const std::exception_ptr& failure);

    // For the app's watchdog, on a thread of its own, while the thread that made the recording
    // is stuck. Ends it as stop() would at this moment, and waits at most that long for the GIF
    // to be whole. Whoever gets the reports needn't answer.
    [[nodiscard]] Rescue rescue(std::chrono::milliseconds longest);

    // Why it is over. Nothing while it goes on.
    [[nodiscard]] std::optional<RecordingEnd> ending();
    [[nodiscard]] bool isCanceled();
    [[nodiscard]] Progress progress();
    [[nodiscard]] std::vector<std::uint64_t> frameBytes() { return pipeline_.frameBytes(); }  // see RecordingPipeline
    [[nodiscard]] Effort effort();

private:
    struct Waiting {
        RecordingControl::Shot shot;
        News news;  // nothing to read if only the pointer is different
    };

    template <typename Decision>
    void decide(const Decision& decision);
    void finish();
    void readPictures(const std::stop_token& stop);
    void hand(Waiting next);
    void forgetEarly(Hundredths now);
    [[nodiscard]] std::optional<Patch> readNow(News news);  // nothing if it isn't shown

    std::function<Moment()> now_;
    Events events_;

    std::mutex mutex_;  // for everything down to the pipeline
    std::condition_variable_any changed_;
    RecordingControl control_;
    std::optional<Waiting> waiting_;
    TileSet missed_;  // changed in looks that nothing was made of. At first that is everything
    bool finishes_ = false;  // nothing comes after what is waiting
    std::optional<bool> isWhole_;  // the GIF, once the pipeline is done with it
    int rescuers_ = 0;
    bool goes_ = false;  // the recorder is being destroyed
    Effort effort_;
    int kept_ = 0;                   // frames
    std::deque<Hundredths> latest_;  // when those of the last second begin

    RecordingPipeline pipeline_;
    bool hasPicture_ = false;  // the pipeline. Only for the thread that reads
    std::jthread reader_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder
