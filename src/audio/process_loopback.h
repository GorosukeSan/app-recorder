// WASAPI process loopback: the sound of one process and its child processes, as 48 kHz 16-bit stereo.
#pragma once
#include "core/win.h"

#include <audioclient.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

inline constexpr int kAudioRate = 48000, kAudioChannels = 2, kAudioFrameBytes = 4;

class ProcessLoopback {
public:
    // samples is interleaved; time is the QPC time of the first frame in 100 ns units (0 = unknown).
    using PacketHandler = std::function<void(const int16_t* samples, uint32_t frames, int64_t time, bool silent)>;
    using IdleHandler = std::function<void()>;  // called at least every 50 ms, also while the app is silent

    ProcessLoopback(PacketHandler onPacket, IdleHandler onIdle) : onPacket_(std::move(onPacket)), onIdle_(std::move(onIdle)) {}
    ProcessLoopback(const ProcessLoopback&) = delete;
    ProcessLoopback& operator=(const ProcessLoopback&) = delete;
    ~ProcessLoopback() { Stop(); }

    bool Start(DWORD pid, std::string& error);
    void Stop();
    uint64_t Packets() const { return packets_.load(); }

private:
    void Run();

    PacketHandler onPacket_;
    IdleHandler onIdle_;
    winrt::com_ptr<IAudioClient> client_;
    winrt::com_ptr<IAudioCaptureClient> capture_;
    winrt::handle ready_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> packets_{0};
};
