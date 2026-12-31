#include "audio/process_loopback.h"

#include "core/text.h"

#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>

using winrt::com_ptr;

namespace {
struct ActivationHandler : winrt::implements<ActivationHandler, IActivateAudioInterfaceCompletionHandler> {
    winrt::handle done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    HRESULT result = E_FAIL;
    com_ptr<IAudioClient> client;

    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
        HRESULT activation = E_FAIL;
        com_ptr<::IUnknown> unknown;
        result = operation->GetActivateResult(&activation, unknown.put());
        if (SUCCEEDED(result)) result = activation;
        if (SUCCEEDED(result)) result = unknown->QueryInterface(IID_PPV_ARGS(client.put()));
        SetEvent(done.get());
        return S_OK;
    }
};
}  // namespace

bool ProcessLoopback::Start(DWORD pid, std::string& error) {
    auto fail = [&](const char* step, HRESULT hr) {
        error = std::string(step) + " failed " + HexCode(hr);
        return false;
    };
    AUDIOCLIENT_ACTIVATION_PARAMS parameters{};
    parameters.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    parameters.ProcessLoopbackParams.TargetProcessId = pid;
    parameters.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT blob{};
    blob.vt = VT_BLOB;
    blob.blob.cbSize = sizeof(parameters);
    blob.blob.pBlobData = (BYTE*)&parameters;

    auto handler = winrt::make_self<ActivationHandler>();
    com_ptr<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &blob, handler.get(), operation.put());
    if (FAILED(hr)) return fail("audio activation", hr);
    if (WaitForSingleObject(handler->done.get(), 5000) != WAIT_OBJECT_0) return fail("audio activation", HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    if (FAILED(handler->result)) return fail("process loopback activation", handler->result);
    client_ = handler->client;

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = kAudioChannels;
    format.nSamplesPerSec = kAudioRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = kAudioFrameBytes;
    format.nAvgBytesPerSec = kAudioRate * kAudioFrameBytes;
    constexpr REFERENCE_TIME kBuffer = 2'000'000;  // 200 ms
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, kBuffer, 0, &format, nullptr);
    if (FAILED(hr)) return fail("audio client setup", hr);
    ready_.attach(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (FAILED(hr = client_->SetEventHandle(ready_.get()))) return fail("audio event setup", hr);
    if (FAILED(hr = client_->GetService(IID_PPV_ARGS(capture_.put())))) return fail("audio capture setup", hr);
    if (FAILED(hr = client_->Start())) return fail("audio start", hr);
    thread_ = std::thread([this] { Run(); });
    return true;
}

void ProcessLoopback::Run() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    while (!stop_) {
        WaitForSingleObject(ready_.get(), 50);
        UINT32 waiting = 0;
        while (!stop_ && SUCCEEDED(capture_->GetNextPacketSize(&waiting)) && waiting > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 time = 0;
            if (FAILED(capture_->GetBuffer(&data, &frames, &flags, nullptr, &time))) break;
            ++packets_;
            if (frames) onPacket_((const int16_t*)data, frames, (int64_t)time, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
            capture_->ReleaseBuffer(frames);
        }
        onIdle_();
    }
    winrt::uninit_apartment();
}

void ProcessLoopback::Stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    if (client_) client_->Stop();
    capture_ = nullptr;
    client_ = nullptr;
}
