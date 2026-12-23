#pragma once

#include "core/Image.h"
#include "recorder/Clip.h"
#include "recorder/Hundredths.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"
#include "recorder/RecordingControl.h"
#include "recorder/RecordingPipeline.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <condition_variable>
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

    // Brings the picture of the recorded area into memory. It gets an image to use again.
    using ReadPicture = std::function<Image(Image reuse)>;

    struct Setup {
        std::shared_ptr<PictureStore> store;  // has the size of the recorded area
        bool showsPointer = true;
        Hundredths step{0};
        Time redraw{0};
        std::function<Moment()> now;
        std::function<void()> prepareWriting;  // see RecordingPipeline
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
        int leftOut = 0;  // because a newer one came before there was time for it
        Time reading{0};  // all together
        Time longestRead{0};
    };

    // Keeps using the sink and threads until it is destroyed. After that nothing is reported.
    Recorder(Setup setup, gif::GifSink& sink, gif::EncodingThreads& threads, Events events);

    // One look at the screen. `appeared` is when the recorded area began to look like this, or
    // nothing if only something else changed. Quick, whatever `read` takes.
    void look(std::optional<Time> appeared, const PointerPlace& pointer, ReadPicture read);
    [[nodiscard]] Time nextLook(Time now);
    void lose();

    void pause(Time pressed);
    void resume();
    void stop(Time pressed);
    void cancel(Time pressed);
    // Finishes a canceled recording, exactly as stop() would have.
    void takeBackCancel();
    void endUnseen(RecordingEnd reason);
    void fail(const std::exception_ptr& failure);

    [[nodiscard]] bool isCanceled();
    [[nodiscard]] Effort effort();

private:
    struct Waiting {
        RecordingControl::Shot shot;
        ReadPicture read;  // empty if only the pointer is different
    };

    template <typename Decision>
    void decide(const Decision& decision);
    void finish();
    void readPictures(const std::stop_token& stop);
    void hand(Waiting next);
    [[nodiscard]] Image readNow(const ReadPicture& picture);

    std::function<Moment()> now_;
    Events events_;

    std::mutex mutex_;  // for everything down to the pipeline
    std::condition_variable_any changed_;
    RecordingControl control_;
    std::optional<Waiting> waiting_;
    bool finishes_ = false;  // nothing comes after what is waiting
    Effort effort_;

    RecordingPipeline pipeline_;
    std::jthread reader_;  // last, so that it ends before the rest goes
};

}  // namespace snip::recorder
