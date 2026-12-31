#include "audio/audio_track.h"

#include "audio/process_loopback.h"
#include "core/clock.h"

#include <algorithm>

namespace {
constexpr int64_t Milliseconds(int64_t ms) { return ms * kAudioRate / 1000; }
constexpr int64_t kSampleFrames = Milliseconds(100);     // longest sample handed to the encoder
constexpr int64_t kGap = Milliseconds(10);               // smaller holes are clock jitter
constexpr int64_t kOverlap = Milliseconds(100);          // later than this: the packet repeats filled silence
constexpr int64_t kIdleDelay = Milliseconds(200);        // packets may still arrive for this long
constexpr int64_t kMixDelay = Milliseconds(300);         // every source has delivered by then
constexpr int64_t kMaxAhead = Milliseconds(10'000);

int64_t ToFrames(int64_t ticks) { return ticks * kAudioRate / kTicksPerSecond; }
int64_t ToTicks(int64_t frames) { return frames * kTicksPerSecond / kAudioRate; }
}  // namespace

void AudioTrack::Begin(int64_t startTime, bool mixSources) {
    std::lock_guard lock(mutex_);
    start_ = startTime;
    mixing_ = mixSources;
    running_ = true;
}

void AudioTrack::Append(const int16_t* samples, int64_t frames) {
    while (frames > 0) {
        int64_t count = std::min(frames, kSampleFrames), time = ToTicks(written_);
        write_(samples, count, time, ToTicks(written_ + count) - time);
        if (samples) samples += count * kAudioChannels;
        written_ += count;
        frames -= count;
    }
}

void AudioTrack::AppendSilenceUntil(int64_t position) { Append(nullptr, position - written_); }

void AudioTrack::AddToMix(const int16_t* samples, int64_t frames, int64_t position) {
    int64_t offset = position - written_, skip = std::max<int64_t>(0, -offset);
    if (skip >= frames || offset > kMaxAhead) return;
    mix_.resize(std::max(mix_.size(), (size_t)((offset + frames) * kAudioChannels)));
    for (int64_t i = skip * kAudioChannels; i < frames * kAudioChannels; ++i) mix_[(size_t)(offset * kAudioChannels + i)] += samples[i];
}

void AudioTrack::FlushMixUntil(int64_t position) {
    int64_t mixed = std::min(position - written_, (int64_t)mix_.size() / kAudioChannels);
    if (mixed > 0) {
        auto end = mix_.begin() + mixed * kAudioChannels;
        std::vector<int16_t> samples;
        samples.reserve(end - mix_.begin());
        for (auto it = mix_.begin(); it != end; ++it) samples.push_back((int16_t)std::clamp(*it, -32768, 32767));
        mix_.erase(mix_.begin(), end);
        Append(samples.data(), mixed);
    }
    AppendSilenceUntil(position);
}

void AudioTrack::OnPacket(const int16_t* samples, uint32_t count, int64_t time, bool silent) {
    std::lock_guard lock(mutex_);
    if (!running_) return;
    int64_t frames = count, now = ToFrames(NowTicks() - start_);
    int64_t position = time ? ToFrames(time - start_) : now - frames;
    if (mixing_) {
        if (!silent) AddToMix(samples, frames, position);
        FlushMixUntil(now - kMixDelay);
        return;
    }
    if (position > written_ + kGap) AppendSilenceUntil(position);
    int64_t skip = position < 0 ? -position : position < written_ - kOverlap ? written_ - position : 0;
    if (skip < frames) Append(silent ? nullptr : samples + skip * kAudioChannels, frames - skip);
}

void AudioTrack::OnIdle() {
    std::lock_guard lock(mutex_);
    if (!running_) return;
    int64_t now = ToFrames(NowTicks() - start_);
    if (mixing_) FlushMixUntil(now - kMixDelay);
    else AppendSilenceUntil(now - kIdleDelay);
}

void AudioTrack::Finish(int64_t endTime) {
    std::lock_guard lock(mutex_);
    if (!running_) return;
    running_ = false;
    if (mixing_) FlushMixUntil(ToFrames(endTime));
    else AppendSilenceUntil(ToFrames(endTime));
}

double AudioTrack::Seconds() {
    std::lock_guard lock(mutex_);
    return written_ / (double)kAudioRate;
}
