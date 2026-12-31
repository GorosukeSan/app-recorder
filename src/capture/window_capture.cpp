#include "capture/window_capture.h"

#include "core/text.h"

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <future>
#include <thread>

using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
using ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

namespace {
constexpr auto kPixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;
constexpr int kPoolBuffers = 2;
constexpr auto kCloseWait = std::chrono::milliseconds(300);

SIZE TextureSize(const com_ptr<ID3D11Texture2D>& texture) {
    D3D11_TEXTURE2D_DESC desc{};
    if (texture) texture->GetDesc(&desc);
    return {(LONG)desc.Width, (LONG)desc.Height};
}

com_ptr<ID3D11Texture2D> CreateTexture(ID3D11Device* device, SIZE size, bool staging) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = size.cx;
    desc.Height = size.cy;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    desc.CPUAccessFlags = staging ? D3D11_CPU_ACCESS_READ : 0;
    com_ptr<ID3D11Texture2D> texture;
    check_hresult(device->CreateTexture2D(&desc, nullptr, texture.put()));
    return texture;
}

// The yellow capture border can only be hidden after access was requested, once per process.
void RequestBorderlessAccess() {
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {  // blocking on the request is not allowed on an STA thread
            try {
                init_apartment(apartment_type::multi_threaded);
                GraphicsCaptureAccess::RequestAccessAsync(GraphicsCaptureAccessKind::Borderless).get();
            } catch (...) {
                // Older Windows versions do not have this API; recording works with the border visible.
            }
        }).join();
    });
}

// Properties that newer Windows versions added; their absence is not an error.
template <class F> bool TryOptional(F set) {
    try { set(); return true; } catch (hresult_error const&) { return false; }
}
}  // namespace

bool CaptureDevice::Create(std::string& error) {
    try {
        auto create = [&](D3D_DRIVER_TYPE type) {
            return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put());
        };
        if (FAILED(create(D3D_DRIVER_TYPE_HARDWARE))) check_hresult(create(D3D_DRIVER_TYPE_WARP));
        if (auto protection = device.try_as<ID3D11Multithread>()) protection->SetMultithreadProtected(TRUE);
        com_ptr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), inspectable.put()));
        winrtDevice = inspectable.as<IDirect3DDevice>();
        return true;
    } catch (hresult_error const& e) {
        error = "Direct3D setup failed: " + Utf8(std::wstring(e.message()));
        return false;
    }
}

bool WindowCapture::Start(std::shared_ptr<CaptureDevice> device, HWND window, const CaptureOptions& options, std::string& error) {
    device_ = std::move(device);
    try {
        if (!GraphicsCaptureSession::IsSupported()) {
            error = "Windows.Graphics.Capture is not supported on this PC";
            return false;
        }
        auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        check_hresult(interop->CreateForWindow(window, guid_of<GraphicsCaptureItem>(), put_abi(item_)));
        poolSize_ = item_.Size();
        pool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(device_->winrtDevice, kPixelFormat, kPoolBuffers, poolSize_);
        frameToken_ = pool_.FrameArrived([weak = weak_from_this()](auto&&, auto&&) {
            if (auto self = weak.lock()) self->OnFrame();
        });
        session_ = pool_.CreateCaptureSession(item_);
        TryOptional([&] { session_.IsCursorCaptureEnabled(options.cursor); });
        RequestBorderlessAccess();
        borderDisabled_ = TryOptional([&] { session_.IsBorderRequired(false); });
        if (options.secondaryWindows) TryOptional([&] { session_.IncludeSecondaryWindows(true); });
        session_.StartCapture();
        return true;
    } catch (hresult_error const& e) {
        error = "capture start failed: " + Utf8(std::wstring(e.message())) + " (" + HexCode(e.code()) + ")";
        return false;
    }
}

void WindowCapture::Stop() {
    if (stopped_.exchange(true) || !device_) return;
    CloseSession();
    std::lock_guard lock(device_->mutex);
    latest_ = nullptr;
    staging_ = nullptr;
}

// Windows sometimes never returns from closing the session of a window that has just gone. A thread of its own keeps
// that from stopping the recording or the GUI; the short wait lets the usual close finish before the process ends.
void WindowCapture::CloseSession() {
    auto closed = std::make_shared<std::promise<void>>();
    auto done = closed->get_future();
    std::thread([closed, device = device_, session = session_, pool = pool_, token = frameToken_]() mutable {
        try {
            init_apartment(apartment_type::multi_threaded);
            if (pool) pool.FrameArrived(token);
            if (session) session.Close();
            if (pool) pool.Close();
        } catch (hresult_error const&) {
            // The window or the device is already gone; there is nothing left to close.
        }
        closed->set_value();
    }).detach();
    done.wait_for(kCloseWait);
}

void WindowCapture::OnFrame() {
    try {
        std::lock_guard lock(device_->mutex);
        if (stopped_) return;
        auto frame = pool_.TryGetNextFrame();
        if (!frame) return;
        auto content = frame.ContentSize();
        com_ptr<ID3D11Texture2D> texture;
        check_hresult(frame.Surface().as<IDirect3DDxgiInterfaceAccess>()->GetInterface(IID_PPV_ARGS(texture.put())));
        SIZE available = TextureSize(texture);
        SIZE size{std::min<LONG>(content.Width, available.cx), std::min<LONG>(content.Height, available.cy)};
        if (size.cx > 0 && size.cy > 0) {
            SIZE current = TextureSize(latest_);
            if (current.cx != size.cx || current.cy != size.cy) latest_ = CreateTexture(device_->device.get(), size, false);
            D3D11_BOX box{0, 0, 0, (UINT)size.cx, (UINT)size.cy, 1};
            device_->context->CopySubresourceRegion(latest_.get(), 0, 0, 0, 0, texture.get(), 0, &box);
            ++frameCount_;
        }
        frame.Close();
        if (content != poolSize_) {
            poolSize_ = content;
            pool_.Recreate(device_->winrtDevice, kPixelFormat, kPoolBuffers, content);
        }
    } catch (hresult_error const&) {
        // A frame can fail while the window closes; the last good frame stays in use.
    }
}

bool WindowCapture::Grab(Image& image, uint64_t& frame) {
    if (!device_) return false;
    std::lock_guard lock(device_->mutex);
    if (!latest_) return false;
    try {
        SIZE size = TextureSize(latest_), current = TextureSize(staging_);
        if (current.cx != size.cx || current.cy != size.cy) staging_ = CreateTexture(device_->device.get(), size, true);
        device_->context->CopyResource(staging_.get(), latest_.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(device_->context->Map(staging_.get(), 0, D3D11_MAP_READ, 0, &mapped));
        image.Reset(size.cx, size.cy);
        for (int y = 0; y < size.cy; ++y)
            std::memcpy(image.At(0, y), (const uint8_t*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)size.cx * 4);
        device_->context->Unmap(staging_.get(), 0);
        frame = frameCount_.load();
        return true;
    } catch (hresult_error const&) {
        return false;
    }
}
