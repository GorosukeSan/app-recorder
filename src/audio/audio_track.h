// Turns loopback packets into one gapless track on the video clock: silence fills the gaps, several sources are mixed.
#pragma once
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

class AudioTrack {
public:
    // Writes frames at a time relative to the start of the recording; samples == nullptr means silence.
    using Writer = std::function<void(const int16_t* samples, int64_t frames, int64_t time, int64_t duration)>;

    explicit AudioTrack(Writer writer) : write_(std::move(writer)) {}
    void Begin(int64_t startTime, bool mixSources);  // packets that arrive earlier are ignored
    void OnPacket(const int16_t* samples, uint32_t frames, int64_t time, bool silent);
    void OnIdle();
    void Finish(int64_t endTime);  // fills up to the end of the picture, relative to the start
    double Seconds();

private:
    void Append(const int16_t* samples, int64_t frames);
    void AppendSilenceUntil(int64_t position);
    void AddToMix(const int16_t* samples, int64_t frames, int64_t position);
    void FlushMixUntil(int64_t position);

    Writer write_;
    std::mutex mutex_;
    bool running_ = false, mixing_ = false;
    int64_t start_ = 0;
    int64_t written_ = 0;        // frames in the track so far
    std::vector<int32_t> mix_;   // interleaved sums of the frames that follow written_
};
