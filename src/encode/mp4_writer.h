// MP4 file writer: H.264 video and optional AAC audio. Writes may come from several threads.
#pragma once
#include "encode/media.h"

#include <mutex>

struct VideoSettings {
    int width = 0, height = 0;
    UINT32 rateNumerator = 30, rateDenominator = 1;
    UINT32 bitrate = 0;
    GUID input = MFVideoFormat_RGB32;  // or NV12
    bool constantBitrate = false;      // makes the file size predictable, when the encoder supports it
    bool hardware = true;
};

class Mp4Writer {
public:
    // audioBytesPerSecond = 0 writes no audio track.
    HRESULT Open(const std::wstring& path, const VideoSettings& video, UINT32 audioBytesPerSecond);
    HRESULT WriteVideo(const void* data, size_t bytes, int64_t time, int64_t duration) { return Write(video_, data, bytes, time, duration); }
    HRESULT WriteAudio(const void* data, size_t bytes, int64_t time, int64_t duration) { return Write(audio_, data, bytes, time, duration); }  // null = silence
    HRESULT WriteAudioSample(IMFSample* sample);
    HRESULT Finalize();
    void Close() { writer_ = nullptr; }

private:
    HRESULT Write(DWORD stream, const void* data, size_t bytes, int64_t time, int64_t duration);

    std::mutex mutex_;
    winrt::com_ptr<IMFSinkWriter> writer_;
    DWORD video_ = 0, audio_ = 0;
};
