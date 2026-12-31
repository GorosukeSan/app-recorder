#include "tools/analyze.h"

#include "capture/image.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/text.h"
#include "encode/frame_reader.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

using winrt::check_hresult;
using winrt::com_ptr;

namespace {
double Decibels(double amplitude) { return amplitude > 1e-10 ? 20 * std::log10(amplitude) : -200; }

// Amplitude of one frequency (Goertzel).
double ToneAmplitude(const std::vector<float>& samples, double frequency, double rate) {
    double w = 2 * std::numbers::pi * frequency / rate, k = 2 * std::cos(w), s1 = 0, s2 = 0;
    for (float sample : samples) {
        double s0 = sample + k * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return 2 * std::hypot(s1 - s2 * std::cos(w), s2 * std::sin(w)) / (double)samples.size();
}

std::string StreamsJson(IMFSourceReader* reader) {
    JsonArray streams;
    for (DWORD i = 0;; ++i) {
        com_ptr<IMFMediaType> type;
        if (FAILED(reader->GetNativeMediaType(i, 0, type.put()))) return streams.Str();
        GUID major{}, subtype{};
        type->GetGUID(MF_MT_MAJOR_TYPE, &major);
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        JsonObject stream;
        if (major == MFMediaType_Video) {
            UINT32 width = 0, height = 0, numerator = 0, denominator = 0;
            MFGetAttributeSize(type.get(), MF_MT_FRAME_SIZE, &width, &height);
            MFGetAttributeRatio(type.get(), MF_MT_FRAME_RATE, &numerator, &denominator);
            stream.Text("type", "video").Text("codec", subtype == MFVideoFormat_H264 ? "h264" : "other").Int("width", width).Int("height", height)
                .Real("fps", denominator ? (double)numerator / denominator : 0, 2);
        } else if (major == MFMediaType_Audio) {
            stream.Text("type", "audio").Text("codec", subtype == MFAudioFormat_AAC ? "aac" : "other")
                .Int("rate", MFGetAttributeUINT32(type.get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0)).Int("channels", MFGetAttributeUINT32(type.get(), MF_MT_AUDIO_NUM_CHANNELS, 0));
        } else {
            stream.Text("type", "other");
        }
        streams.Raw(stream.Str());
    }
}

// Measures while decoding, so that long recordings do not have to fit into memory.
class LevelMeter {
public:
    LevelMeter(double rate, const AnalyzeOptions& options) : rate_(rate), options_(options), size_(std::max<size_t>(64, (size_t)(options.windowSeconds * rate))) {
        window_.reserve(size_);
    }
    void Add(float sample) {
        ++count_;
        peak_ = std::max(peak_, std::fabs((double)sample));
        window_.push_back(sample);
        if (window_.size() == size_) CloseWindow();
    }
    double Seconds() const { return count_ / rate_; }
    std::string Json() {
        for (float sample : window_) energy_ += (double)sample * sample;  // the rest that filled no window
        window_.clear();
        return JsonObject().Real("seconds", count_ / rate_).Real("peak_db", Decibels(peak_), 2)
            .Real("rms_db", Decibels(count_ ? std::sqrt(energy_ / count_) : 0), 2).Raw("windows", windows_.Str()).Str();
    }

private:
    void CloseWindow() {
        double energy = 0;
        for (float sample : window_) energy += (double)sample * sample;
        energy_ += energy;
        JsonObject json;
        json.Real("t", (count_ - size_) / rate_, 2).Real("rms_db", Decibels(std::sqrt(energy / size_)), 2);
        for (double frequency : options_.frequencies) json.Real(std::format("{:.0f}hz_db", frequency), Decibels(ToneAmplitude(window_, frequency, rate_)), 2);
        windows_.Raw(json.Str());
        window_.clear();
    }

    double rate_;
    const AnalyzeOptions& options_;
    size_t size_;
    std::vector<float> window_;
    double count_ = 0, peak_ = 0, energy_ = 0;
    JsonArray windows_;
};

// Length of the sound according to the file, without decoding it.
double SoundSeconds(const std::wstring& path, DWORD stream) {
    std::string error;
    auto reader = OpenMedia(path, error);
    if (!reader) throw winrt::hresult_error(E_FAIL, winrt::hstring(Wide(error)));
    check_hresult(reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE));
    check_hresult(reader->SetStreamSelection(stream, TRUE));
    for (int64_t total = 0;;) {
        DWORD flags = 0;
        com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, sample.put()));
        if (flags & MF_SOURCE_READERF_ERROR) throw winrt::hresult_error(E_FAIL, L"cannot read the sound");
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return (double)total / kTicksPerSecond;
        LONGLONG duration = 0;
        if (sample && SUCCEEDED(sample->GetSampleDuration(&duration))) total += duration;
    }
}

// An MP4 is a row of boxes that begin with their size. In a file that was cut off, one reaches past the end.
bool CutOff(const std::wstring& path) {
    winrt::file_handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    const uint64_t end = (uint64_t)std::max<int64_t>(0, FileSize(path));
    for (uint64_t at = 0; file && at < end;) {
        BYTE head[16]{};
        DWORD read = 0;
        LARGE_INTEGER position;
        position.QuadPart = (LONGLONG)at;
        if (!SetFilePointerEx(file.get(), position, nullptr, FILE_BEGIN) || !ReadFile(file.get(), head, sizeof(head), &read, nullptr) || read < 8) return true;
        auto number = [&](int from, int bytes) {
            uint64_t value = 0;
            for (int i = 0; i < bytes; ++i) value = value << 8 | head[from + i];
            return value;
        };
        uint64_t size = number(0, 4);
        if (size == 1) size = number(8, 8);    // a large box has its size after the name
        if (size == 0) return false;           // up to the end of the file
        if (size < 8 || size > end - at) return true;
        at += size;
    }
    return false;
}

bool MuchShorter(double seconds, double whole) { return whole - seconds > 1 + 0.05 * whole; }

bool MeasureAudio(const std::wstring& path, IMFSourceReader* reader, DWORD stream, const AnalyzeOptions& options, JsonObject& result, std::string& error) {
    check_hresult(reader->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE));
    check_hresult(reader->SetStreamSelection(stream, TRUE));
    com_ptr<IMFMediaType> wanted, type;
    check_hresult(MFCreateMediaType(wanted.put()));
    wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    check_hresult(reader->SetCurrentMediaType(stream, nullptr, wanted.get()));
    check_hresult(reader->GetCurrentMediaType(stream, type.put()));
    const UINT32 channels = std::max(1u, MFGetAttributeUINT32(type.get(), MF_MT_AUDIO_NUM_CHANNELS, 2));
    LevelMeter meter(MFGetAttributeUINT32(type.get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000), options);
    for (;;) {
        DWORD flags = 0;
        com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, sample.put()));
        if (flags & MF_SOURCE_READERF_ERROR) throw winrt::hresult_error(E_FAIL, L"cannot decode the sound");
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            const double seconds = meter.Seconds(), duration = MediaDuration(reader);
            result.Raw("audio", meter.Json());
            if (!MuchShorter(seconds, duration)) return true;
            // The decoder skips what it cannot read and reports a normal end. Only the file tells this from a short track.
            if (const double stored = SoundSeconds(path, stream); MuchShorter(seconds, stored)) {
                error = std::format("cannot decode the sound: only {:.1f} of {:.1f} seconds can be read; the file is damaged", seconds, stored);
                return false;
            }
            if (CutOff(path)) {
                error = std::format("the file is incomplete: it ends after {:.1f} of {:.1f} seconds of sound", seconds, duration);
                return false;
            }
            result.Text("warning", std::format("the file has {:.1f} seconds of sound for {:.1f} seconds of video", seconds, duration));
            return true;
        }
        if (!sample) continue;
        com_ptr<IMFMediaBuffer> buffer;
        check_hresult(sample->ConvertToContiguousBuffer(buffer.put()));
        BYTE* data = nullptr;
        DWORD length = 0;
        check_hresult(buffer->Lock(&data, nullptr, &length));
        const float* values = (const float*)data;
        for (size_t frame = 0; frame < length / sizeof(float) / channels; ++frame) {
            float sum = 0;
            for (UINT32 c = 0; c < channels; ++c) sum += values[frame * channels + c];
            meter.Add(sum / channels);
        }
        buffer->Unlock();
    }
}

bool ExtractFrame(const std::wstring& path, const AnalyzeOptions& options, JsonObject& result, std::string& error) {
    FrameReader reader;
    if (!reader.Open(path, error)) return false;
    // Seeking lands on the key frame before the time; decoding goes on from there. Past the end, the last frame is used.
    double at = std::min(*options.frameAt, reader.Duration());
    reader.Seek(at);
    for (;;) {
        auto next = reader.Next(error);
        if (next == FrameReader::Result::Failed) return false;
        if (next == FrameReader::Result::End || reader.Time() >= at) break;
    }
    Image image;
    if (!reader.Copy(image)) {
        error = "no frame at this time";
        return false;
    }
    double sum[3] = {};
    for (size_t i = 0; i < image.pixels.size(); i += 4)
        for (int c = 0; c < 3; ++c) sum[c] += image.pixels[i + 2 - c];
    double pixels = (double)image.width * image.height;
    JsonArray mean;
    for (double channel : sum) mean.Raw(std::format("{:.1f}", channel / pixels));
    JsonObject frame;
    frame.Real("t", *options.frameAt, 2).Real("frame_time", reader.Time()).Int("width", image.width).Int("height", image.height).Raw("mean_rgb", mean.Str());
    if (!options.framePng.empty()) {
        std::wstring png = FullPath(options.framePng);
        if (!SavePng(png, image)) {
            error = "cannot write " + Utf8(png);
            return false;
        }
        frame.Text("png", png);
    }
    result.Raw("frame", frame.Str());
    return true;
}
}  // namespace

bool AnalyzeVideo(const std::wstring& input, const AnalyzeOptions& options, JsonObject& result, std::string& error) {
    std::wstring path = FullPath(input);
    if (options.frameAt && !options.framePng.empty() && SameFile(path, options.framePng)) {
        error = "the picture must not replace the video";
        return false;
    }
    auto reader = OpenMedia(path, error);
    if (!reader) return false;
    MediaStreams streams = FindStreams(reader.get());
    result.Text("file", path).Real("duration", MediaDuration(reader.get())).Raw("streams", StreamsJson(reader.get()));
    if (streams.audio && options.audio && !MeasureAudio(path, reader.get(), *streams.audio, options, result, error)) return false;
    return !options.frameAt || ExtractFrame(path, options, result, error);
}
