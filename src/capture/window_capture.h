// Windows.Graphics.Capture of single windows on one shared D3D11 device.
#pragma once
#include "capture/image.h"
#include "core/win.h"

#include <d3d11_4.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

struct CaptureDevice {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice{nullptr};
    std::mutex mutex;  // the immediate context is used from capture callbacks and from the render loop

    bool Create(std::string& error);
};

struct CaptureOptions {
    bool cursor = false;
    bool secondaryWindows = false;  // Windows 11 24H2 and later
};

// Create with std::make_shared: late frame callbacks hold a weak reference.
class WindowCapture : public std::enable_shared_from_this<WindowCapture> {
public:
    ~WindowCapture() { Stop(); }
    bool Start(std::shared_ptr<CaptureDevice> device, HWND window, const CaptureOptions& options, std::string& error);
    void Stop();
    bool Grab(Image& image, uint64_t& frame);  // newest frame; false while there is none
    uint64_t FrameCount() const { return frameCount_.load(); }
    bool BorderDisabled() const { return borderDisabled_; }

private:
    void OnFrame();
    void CloseSession();

    std::shared_ptr<CaptureDevice> device_;  // shared: a late callback still locks its mutex
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    winrt::event_token frameToken_{};
    winrt::com_ptr<ID3D11Texture2D> latest_, staging_;
    winrt::Windows::Graphics::SizeInt32 poolSize_{};
    std::atomic<uint64_t> frameCount_{0};
    std::atomic<bool> stopped_{false};
    bool borderDisabled_ = false;
};
