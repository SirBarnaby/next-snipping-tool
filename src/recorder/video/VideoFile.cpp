#include "recorder/video/VideoFile.h"

#include "files/Disk.h"
#include "recorder/FrameRenderer.h"
#include "recorder/gif/OneFrame.h"
#include "recorder/video/VideoPicture.h"
#include "win/Com.h"

#include <codecapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace snip::recorder::video {
namespace {

// Out of 100. Above this the files get much larger, and nobody sees a difference.
constexpr UINT32 Quality = 85;
// Only to begin with, since the quality decides. Without one the encoder isn't content.
constexpr UINT32 BitsPerSecond = 8'000'000;

// As require(), but with the number that the rest of Windows has for it, such as for a full disk.
void check(HRESULT result, const char* what) {
    if (FAILED(result)) {
        const bool hasOne = HRESULT_FACILITY(result) == FACILITY_WIN32;
        throw std::system_error(hasOne ? HRESULT_CODE(result) : result, std::system_category(), what);
    }
}

// Windows' parts for videos, for as long as this is there.
class Media {
public:
    Media() { check(MFStartup(MF_VERSION, MFSTARTUP_LITE), "MFStartup"); }
    ~Media() { MFShutdown(); }
    Media(const Media&) = delete;
    Media& operator=(const Media&) = delete;
};

// A file that goes again unless it was finished.
class NewFile {
public:
    explicit NewFile(const std::wstring& path) : path_(path) {
        check(MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_FAIL_IF_EXIST, MF_FILEFLAGS_NONE, path.c_str(), &stream_),
              "MFCreateFile");
    }
    ~NewFile() {
        if (stream_) {
            stream_->Close();
            stream_.Reset();
            DeleteFileW(path_.c_str());
        }
    }
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;

    [[nodiscard]] IMFByteStream* stream() const noexcept { return stream_.Get(); }
    void finish() {
        // The writer has closed it already, once everything was in it, and Windows calls that a wrong parameter.
        if (const HRESULT closed = stream_->Close(); closed != E_INVALIDARG) {
            check(closed, "closing the video");
        }
        stream_.Reset();
    }

private:
    std::wstring path_;
    ComPtr<IMFByteStream> stream_;
};

ComPtr<IMFAttributes> attributes(UINT32 count) {
    ComPtr<IMFAttributes> made;
    check(MFCreateAttributes(&made, count), "MFCreateAttributes");
    return made;
}

// What the pictures have in common before and after they are encoded.
ComPtr<IMFMediaType> typeOf(const GUID& kind, Extent size, std::size_t frames, Time length) {
    ComPtr<IMFMediaType> type;
    check(MFCreateMediaType(&type), "MFCreateMediaType");
    check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "the kind of the stream");
    check(type->SetGUID(MF_MT_SUBTYPE, kind), "the kind of the pictures");
    check(MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, size.width, size.height), "the size of the video");
    check(MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1), "the shape of a pixel");
    check(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive), "the order of the rows");
    // Each frame has its own time, so this only says how many there are, more or less.
    const auto each = std::chrono::round<Hundredths>(length / static_cast<std::int64_t>(frames)).count();
    check(MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, 100, static_cast<UINT32>(std::max<std::int64_t>(1, each))), "the frame rate");
    // A player that isn't told guesses, and then the colors are a little off.
    const bool isLarge = matrixFor(size) == Matrix::Bt709;
    const UINT32 matrix = isLarge ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601;
    check(type->SetUINT32(MF_MT_YUV_MATRIX, matrix), "the colors");
    check(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235), "the range of the colors");
    check(type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709), "the primary colors");
    check(type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709), "the curve of the colors");
    return type;
}

class Writer {
public:
    Writer(IMFByteStream* to, Extent size, const std::vector<VideoFrame>& frames) {
        const Time length = frames.back().start + frames.back().length;
        const ComPtr<IMFAttributes> how = attributes(1);
        check(how->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4), "the kind of the file");
        check(MFCreateSinkWriterFromURL(nullptr, to, how.Get(), &writer_), "MFCreateSinkWriterFromURL");

        const ComPtr<IMFMediaType> encoded = typeOf(MFVideoFormat_H264, size, frames.size(), length);
        check(encoded->SetUINT32(MF_MT_AVG_BITRATE, BitsPerSecond), "the bit rate");
        check(encoded->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High), "the profile");
        check(writer_->AddStream(encoded.Get(), &stream_), "AddStream");

        const ComPtr<IMFMediaType> given = typeOf(MFVideoFormat_NV12, size, frames.size(), length);
        check(given->SetUINT32(MF_MT_DEFAULT_STRIDE, size.width), "the length of a row");
        check(given->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE), "that each picture is whole");
        const ComPtr<IMFAttributes> encoding = attributes(3);
        check(encoding->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_Quality), "what decides");
        check(encoding->SetUINT32(CODECAPI_AVEncCommonQuality, Quality), "the quality");
        // Some players show the first frame late if there are frames that need a later one.
        check(encoding->SetUINT32(CODECAPI_AVEncMPVDefaultBPictureCount, 0), "the order of the frames");
        check(writer_->SetInputMediaType(stream_, given.Get(), encoding.Get()), "SetInputMediaType");
        check(writer_->BeginWriting(), "BeginWriting");
    }

    // Waits while the encoder has enough to do.
    void add(IMFMediaBuffer* picture, const VideoFrame& frame) {
        ComPtr<IMFSample> sample;
        check(MFCreateSample(&sample), "MFCreateSample");
        check(sample->AddBuffer(picture), "AddBuffer");
        check(sample->SetSampleTime(frame.start.count()), "SetSampleTime");
        check(sample->SetSampleDuration(frame.length.count()), "SetSampleDuration");
        check(writer_->WriteSample(stream_, sample.Get()), "WriteSample");
    }

    void finish() { check(writer_->Finalize(), "Finalize"); }

private:
    ComPtr<IMFSinkWriter> writer_;
    DWORD stream_ = 0;
};

// The encoder can still read the last one while the next is made, so each has its own.
ComPtr<IMFMediaBuffer> bufferOf(const Image& picture, Extent whole) {
    const auto size = static_cast<DWORD>(bytesOf(whole));
    ComPtr<IMFMediaBuffer> buffer;
    check(MFCreateMemoryBuffer(size, &buffer), "MFCreateMemoryBuffer");
    BYTE* bytes = nullptr;
    check(buffer->Lock(&bytes, nullptr, nullptr), "Lock");
    toNv12(picture, whole, std::as_writable_bytes(std::span(bytes, size)));
    check(buffer->Unlock(), "Unlock");
    check(buffer->SetCurrentLength(size), "SetCurrentLength");
    return buffer;
}

// The pictures of a clip for a video. A GIF has few colors because it must, a video only if they are the point.
class Pictures {
public:
    Pictures(const Clip& clip, Extent size) : renderer_(clip, size) {
        if (clip.view.colors.mode == ColorMode::Monochrome) {
            reducer_.emplace(std::make_shared<const gif::Palette>(gif::paletteFor(clip.view.colors)));
        }
    }

    // Valid until the next call.
    const Image& render(const ClipFrame& frame) {
        const Image& picture = renderer_.render(frame);
        if (!reducer_) {
            return picture;
        }
        reduced_ = picture;
        reducer_->reduce(reduced_, renderer_.changed());
        return reduced_;
    }

private:
    FrameRenderer renderer_;
    std::optional<gif::ColorReducer> reducer_;
    Image reduced_;
};

bool hasParts() noexcept {
    for (const wchar_t* const name : {L"mfplat.dll", L"mfreadwrite.dll"}) {
        // It stays loaded, and then it is the one that the calls in here go to.
        if (!LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            return false;
        }
    }
    const MFT_REGISTER_TYPE_INFO wanted{.guidMajorType = MFMediaType_Video, .guidSubtype = MFVideoFormat_H264};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    const UINT32 kinds = MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER;
    if (FAILED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, kinds, nullptr, &wanted, &found, &count))) {
        return false;
    }
    for (UINT32 i = 0; i < count; ++i) {
        found[i]->Release();
    }
    CoTaskMemFree(static_cast<void*>(found));
    return count > 0;
}

// As a new file.
void write(const Clip& clip, const std::wstring& file) {
    const VideoSize size = videoSize({.width = clip.view.width(), .height = clip.view.height()});
    const std::vector<VideoFrame> frames = videoFrames(clip);
    const ComHere com;
    const Media media;
    NewFile target(file);
    {
        Writer writer(target.stream(), size.whole, frames);
        Pictures pictures(clip, size.picture);
        ComPtr<IMFMediaBuffer> picture;
        std::optional<std::size_t> shown;
        for (const VideoFrame& frame : frames) {
            if (shown != frame.frame) {  // or it comes once more
                picture = bufferOf(pictures.render(clip.frames[frame.frame]), size.whole);
                shown = frame.frame;
            }
            writer.add(picture.Get(), frame);
        }
        writer.finish();
    }
    target.finish();
}

}  // namespace

bool canWriteVideos() noexcept {
    static const bool can = hasParts();
    return can;
}

void saveVideo(const Clip& clip, const std::wstring& file) {
    if (!canWriteVideos()) {
        throw std::system_error(ERROR_NOT_SUPPORTED, std::system_category(), "writing a video");
    }
    files::removeUnfinished(file);
    const std::wstring unfinished = files::unfinishedName(file);
    write(clip, unfinished);
    const DWORD error = files::stampOf(file) != 0 ? files::replaceFile(file, unfinished) : files::moveFile(unfinished, file);
    if (error != ERROR_SUCCESS) {
        DeleteFileW(unfinished.c_str());
        throw std::system_error(static_cast<int>(error), std::system_category(), "saving a video");
    }
}

}  // namespace snip::recorder::video
