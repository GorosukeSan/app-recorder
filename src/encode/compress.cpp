#include "encode/compress.h"

#include "capture/image.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/text.h"
#include "encode/frame_reader.h"
#include "encode/mp4_writer.h"

#include <algorithm>
#include <cmath>

using winrt::check_hresult;
using winrt::com_ptr;

namespace {
constexpr UINT32 kAudioBytesPerSecond = 12000;  // 96 kbps
constexpr double kMinVideoBitrate = 100'000;
constexpr int kMaxAttempts = 3;

struct Encoded { int width = 0, height = 0; };

// Decoded picture of the source, either in the decoder's own NV12 (no color conversion) or in RGB32.
struct VideoSource {
    com_ptr<IMFMediaType> type;
    bool nv12 = false;
    int width = 0, height = 0;    // visible picture
    int planeHeight = 0;          // rows in the buffer
};

VideoSource SelectVideo(IMFSourceReader* reader, const MediaStreams& streams) {
    VideoSource video;
    DWORD stream = *streams.video;
    check_hresult(reader->SetStreamSelection(stream, TRUE));
    video.nv12 = SUCCEEDED(reader->SetCurrentMediaType(stream, nullptr, VideoType(MFVideoFormat_NV12).get()));
    if (!video.nv12) check_hresult(reader->SetCurrentMediaType(stream, nullptr, VideoType(MFVideoFormat_RGB32).get()));
    check_hresult(reader->GetCurrentMediaType(stream, video.type.put()));
    UINT32 width = streams.width, height = streams.height;
    MFGetAttributeSize(video.type.get(), MF_MT_FRAME_SIZE, &width, &height);
    video.planeHeight = (int)height;
    video.width = (int)std::min(width, streams.width);
    video.height = (int)std::min(height, streams.height);
    MFVideoArea area{};
    if (SUCCEEDED(video.type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&area, sizeof(area), nullptr)) && area.Area.cx > 0 && area.Area.cy > 0) {
        video.width = std::min<int>(video.width, area.Area.cx);
        video.height = std::min<int>(video.height, area.Area.cy);
    }
    return video;
}

void ResizeNv12(IMFSample* sample, const VideoSource& source, int width, int height, std::vector<uint8_t>& out) {
    com_ptr<IMFMediaBuffer> buffer;
    DWORD buffers = 0;
    check_hresult(sample->GetBufferCount(&buffers));
    check_hresult(buffers == 1 ? sample->GetBufferByIndex(0, buffer.put()) : sample->ConvertToContiguousBuffer(buffer.put()));
    DWORD length = 0;
    check_hresult(buffer->GetCurrentLength(&length));
    BYTE* data = nullptr;
    LONG pitch = 0;
    auto buffer2d = buffer.try_as<IMF2DBuffer>();
    if (buffer2d) {
        check_hresult(buffer2d->Lock2D(&data, &pitch));
    } else {
        check_hresult(buffer->Lock(&data, nullptr, nullptr));
        pitch = (LONG)MFGetAttributeUINT32(source.type.get(), MF_MT_DEFAULT_STRIDE, 0);
        if (pitch <= 0) pitch = (LONG)(length * 2ll / 3 / source.planeHeight);
    }
    // Decoders may allocate more luma rows than the media type says (2080 for 2076). The buffer length gives the real
    // number, and with it the place where the chroma plane starts.
    int rows = source.planeHeight, measured = pitch > 0 ? (int)(length * 2ll / 3 / pitch) : 0;
    if (measured >= rows && measured <= rows + 64) rows = measured;
    out.resize((size_t)width * height * 3 / 2);
    ResizePlane(data, source.width, source.height, pitch, 1, out.data(), width, height, width);
    ResizePlane(data + (size_t)pitch * rows, source.width / 2, source.height / 2, pitch, 2, out.data() + (size_t)width * height, width / 2, height / 2, width);
    if (buffer2d) buffer2d->Unlock2D();
    else buffer->Unlock();
}

Encoded Encode(const std::wstring& from, const std::wstring& to, const CompressOptions& options, UINT32 bitrate) {
    std::string error;
    auto reader = OpenMedia(from, error);
    if (!reader) throw winrt::hresult_error(E_FAIL, winrt::hstring(Wide(error)));
    MediaStreams streams = FindStreams(reader.get());
    if (!streams.video || !streams.width || !streams.height) throw winrt::hresult_error(E_FAIL, L"no video stream");
    check_hresult(reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE));
    VideoSource source = SelectVideo(reader.get(), streams);
    bool audio = streams.audio && SUCCEEDED(reader->SetCurrentMediaType(*streams.audio, nullptr, PcmType().get())) &&
                 SUCCEEDED(reader->SetStreamSelection(*streams.audio, TRUE));

    // The aspect is kept and nothing is enlarged. The width is a multiple of 16 for the encoder, the height even.
    int height = std::min(source.height, options.maxHeight);
    int width = std::max(64, ((int)std::lround((double)source.width * height / source.height) + 8) & ~15);
    height = std::max(64, height & ~1);
    VideoSettings settings;
    settings.width = width;
    settings.height = height;
    settings.rateNumerator = streams.rateNumerator;
    settings.rateDenominator = streams.rateDenominator;
    settings.bitrate = bitrate;
    settings.input = source.nv12 ? MFVideoFormat_NV12 : MFVideoFormat_RGB32;
    settings.constantBitrate = true;
    Mp4Writer writer;
    check_hresult(writer.Open(to, settings, audio ? kAudioBytesPerSecond : 0));

    const int64_t frameDuration = kTicksPerSecond * streams.rateDenominator / streams.rateNumerator;
    std::vector<uint8_t> planes;
    Image full, resized;
    for (bool videoDone = false, audioDone = !audio; !videoDone || !audioDone;) {
        if (options.cancelled && options.cancelled()) throw winrt::hresult_error(E_ABORT, L"Windows is shutting down");
        DWORD stream = 0, flags = 0;
        LONGLONG time = 0, duration = 0;
        com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &stream, &flags, &time, sample.put()));
        if (flags & MF_SOURCE_READERF_ERROR) throw winrt::hresult_error(E_FAIL, L"cannot decode the video");
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) (stream == *streams.video ? videoDone : audioDone) = true;
        if (!sample) continue;
        if (stream != *streams.video) {
            check_hresult(writer.WriteAudioSample(sample.get()));
            continue;
        }
        if (FAILED(sample->GetSampleDuration(&duration)) || duration <= 0) duration = frameDuration;
        if (source.nv12) {
            ResizeNv12(sample.get(), source, width, height, planes);
            check_hresult(writer.WriteVideo(planes.data(), planes.size(), time, duration));
        } else {
            if (!CopyRgbSample(sample.get(), source.type.get(), source.width, source.height, full)) throw winrt::hresult_error(E_FAIL, L"cannot read a decoded frame");
            ResizeImage(full, resized, width, height);
            check_hresult(writer.WriteVideo(resized.pixels.data(), resized.pixels.size(), time, duration));
        }
    }
    check_hresult(writer.Finalize());
    return {width, height};
}
}  // namespace

bool CompressVideo(const std::wstring& source, const std::wstring& output, const CompressOptions& options, JsonObject& result, std::string& error) {
    std::wstring from = FullPath(source), to = FullPath(output.empty() ? WithSuffix(source, L".small.mp4") : output);
    if (SameFile(from, to)) {
        error = "the output must differ from the original";
        return false;
    }
    double seconds = 0;
    {
        auto reader = OpenMedia(from, error);
        if (!reader) return false;
        seconds = MediaDuration(reader.get());
    }
    if (seconds <= 0) {
        error = "cannot read the duration";
        return false;
    }
    // Room for video: 8% safety, 2% container overhead and the audio track are taken off. More than about 6 Mbps at
    // 1080 lines would not look better.
    const double maxBytes = options.maxMegabytes * 1e6;
    const double ceiling = std::max(1e6, 6e6 * options.maxHeight / 1080.0);
    double bitrate = std::clamp(maxBytes * 0.92 * 0.98 * 8 / seconds - kAudioBytesPerSecond * 8, kMinVideoBitrate, ceiling);

    // Written under another name first, so that a failed run never leaves a broken file under the final one.
    TemporaryFile partial;
    CreateParentFolders(to);
    if (!partial.Create(to, L".mp4")) {
        error = "cannot write next to " + Utf8(to) + ": " + Utf8(LastErrorText());
        return false;
    }
    Encoded encoded;
    int64_t bytes = 0;
    int attempt = 0;
    try {
        for (;;) {
            encoded = Encode(from, partial.Path(), options, (UINT32)bitrate);
            bytes = FileSize(partial.Path());
            if (++attempt == kMaxAttempts || bytes <= maxBytes || bitrate <= kMinVideoBitrate) break;
            bitrate = std::max(kMinVideoBitrate, bitrate * maxBytes * 0.9 / bytes);
        }
    } catch (winrt::hresult_error const& e) {
        error = "compression failed: " + Utf8(std::wstring(e.message())) + " (" + HexCode(e.code()) + ")";
        return false;
    }
    if (output.empty()) {
        if (std::wstring name = partial.MoveBeside(to); name.empty()) {
            error = "cannot write " + Utf8(to) + ": " + Utf8(LastErrorText());
            return false;
        } else {
            to = name;
        }
    } else if (!partial.MoveTo(to)) {
        error = "cannot write " + Utf8(to) + ": " + Utf8(LastErrorText());
        return false;
    }
    result.Text("compressed_output", to).Int("compressed_size", bytes).Int("compressed_width", encoded.width).Int("compressed_height", encoded.height)
        .Int("compressed_video_kbps", (int64_t)(bitrate / 1000)).Real("compressed_target_mb", options.maxMegabytes, 1)
        .Bool("compressed_fits", bytes <= maxBytes).Int("compressed_attempts", attempt);
    return true;
}
