#include "tools/test_window.h"

#include "core/text.h"

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <atomic>
#include <cmath>
#include <format>
#include <numbers>
#include <thread>

using winrt::check_hresult;
using winrt::com_ptr;

namespace {
constexpr uint32_t kSecondColor = 0xDCC81E, kPopupColor = 0x1EC83C;
enum Timer : UINT_PTR { kRepaint = 1, kClose, kResize, kMinimize, kRestore, kHide, kOpenPopup, kClosePopup, kOpenMenu, kCloseMenu };

COLORREF ToColorRef(uint32_t rgb) { return RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255); }

struct WindowState {
    const TestWindowOptions& options;
    uint32_t color;
    ULONGLONG start = GetTickCount64();
    HWND popup = nullptr;
};

void Paint(HWND window, const WindowState& state) {
    PAINTSTRUCT paint;
    HDC screen = BeginPaint(window, &paint);
    RECT area;
    GetClientRect(window, &area);
    HDC dc = CreateCompatibleDC(screen);
    UniqueGdi<HBITMAP> bitmap(CreateCompatibleBitmap(screen, area.right, area.bottom));
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap.get());
    UniqueGdi<HBRUSH> background(CreateSolidBrush(ToColorRef(state.color)));
    FillRect(dc, &area, background.get());
    double seconds = (GetTickCount64() - state.start) / 1000.0;
    int bar = (int)(std::fmod(seconds, 2.0) / 2.0 * area.right);  // something that always moves
    RECT barArea{bar, area.bottom - 30, bar + 40, area.bottom - 10}, textArea{20, 20, area.right - 20, area.bottom - 40};
    FillRect(dc, &barArea, (HBRUSH)GetStockObject(WHITE_BRUSH));
    UniqueGdi<HFONT> font(CreateFontW(32, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI"));
    HGDIOBJ oldFont = SelectObject(dc, font.get());
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    std::wstring text = std::format(L"{}\n{:.1f} s", state.options.title, seconds);
    if (state.options.toneHz > 0) text += std::format(L"  {:.0f} Hz", state.options.toneHz);
    DrawTextW(dc, text.c_str(), -1, &textArea, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    BitBlt(screen, 0, 0, area.right, area.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteDC(dc);
    EndPaint(window, &paint);
}

HWND OpenPopup(HWND owner) {
    WNDCLASSW popupClass{};
    popupClass.lpfnWndProc = DefWindowProcW;
    popupClass.hInstance = GetModuleHandleW(nullptr);
    popupClass.lpszClassName = L"AppRecorderOpen.TestPopup";
    static const UniqueGdi<HBRUSH> background(CreateSolidBrush(ToColorRef(kPopupColor)));
    popupClass.hbrBackground = background.get();
    RegisterClassW(&popupClass);
    RECT frame;
    GetWindowRect(owner, &frame);  // half of the popup sticks out of its owner
    HWND popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, popupClass.lpszClassName, L"", WS_POPUP | WS_BORDER,
                                 frame.right - 150, frame.bottom - 100, 260, 160, owner, nullptr, popupClass.hInstance, nullptr);
    ShowWindow(popup, SW_SHOWNOACTIVATE);
    return popup;
}

void ShowMenu(HWND owner) {
    HMENU menu = CreatePopupMenu();
    for (int i = 1; i <= 8; ++i) AppendMenuW(menu, MF_STRING, i, std::format(L"Menu item {}", i).c_str());
    RECT frame;
    GetWindowRect(owner, &frame);
    SetTimer(owner, kCloseMenu, 2000, nullptr);
    TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, frame.left + 60, frame.top + 80, 0, owner, nullptr);
    DestroyMenu(menu);
}

void OnTimer(HWND window, UINT_PTR timer, WindowState& state) {
    if (timer == kRepaint) {
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    KillTimer(window, timer);
    switch (timer) {
    case kClose: DestroyWindow(window); break;
    case kResize: SetWindowPos(window, nullptr, 0, 0, 900, 380, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); break;
    case kMinimize:
        ShowWindow(window, SW_SHOWMINNOACTIVE);
        SetTimer(window, kRestore, 1500, nullptr);
        break;
    case kHide: ShowWindow(window, SW_HIDE); break;
    case kRestore: ShowWindow(window, SW_SHOWNOACTIVATE); break;
    case kOpenPopup:
        state.popup = OpenPopup(window);
        SetTimer(window, kClosePopup, 2500, nullptr);
        break;
    case kClosePopup: DestroyWindow(state.popup); break;
    case kOpenMenu: ShowMenu(window); break;
    case kCloseMenu: EndMenu(); break;
    }
}

LRESULT CALLBACK TestWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lParam)->lpCreateParams);
    auto* state = (WindowState*)GetWindowLongPtrW(window, GWLP_USERDATA);
    switch (message) {
    case WM_TIMER: OnTimer(window, wParam, *state); return 0;
    case WM_PAINT: Paint(window, *state); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void PlayTone(const TestWindowOptions& options, const std::atomic<bool>& stop) try {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    auto devices = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
    com_ptr<IMMDevice> device;
    check_hresult(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put()));
    com_ptr<IAudioClient> client;
    check_hresult(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.put_void()));
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    format.nChannels = 2;
    format.nSamplesPerSec = 48000;
    format.wBitsPerSample = 32;
    format.nBlockAlign = 8;
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    check_hresult(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 1'000'000, 0, &format, nullptr));
    UINT32 capacity = 0;
    check_hresult(client->GetBufferSize(&capacity));
    com_ptr<IAudioRenderClient> render;
    check_hresult(client->GetService(IID_PPV_ARGS(render.put())));
    check_hresult(client->Start());
    for (uint64_t frame = 0; !stop; Sleep(10)) {
        UINT32 queued = 0;
        check_hresult(client->GetCurrentPadding(&queued));
        BYTE* data = nullptr;
        if (queued == capacity) continue;
        check_hresult(render->GetBuffer(capacity - queued, &data));
        float* sample = (float*)data;
        for (UINT32 i = queued; i < capacity; ++i, ++frame) {
            double t = frame / 48000.0;
            bool on = options.continuousTone || std::fmod(t, 2.0) < 1.0;
            float value = on ? (float)(options.amplitude * std::sin(2 * std::numbers::pi * std::fmod(options.toneHz * t, 1.0))) : 0.0f;
            *sample++ = value;
            *sample++ = value;
        }
        check_hresult(render->ReleaseBuffer(capacity - queued, 0));
    }
    client->Stop();
} catch (winrt::hresult_error const&) {
    // A PC without a sound device still shows the window.
}
}  // namespace

void RunTestWindow(const TestWindowOptions& options, const std::function<void(HWND)>& onReady) {
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = TestWindowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.lpszClassName = L"AppRecorderOpen.TestWindow";
    RegisterClassW(&windowClass);
    auto create = [&](const wchar_t* title, WindowState& state, int x, int y, int width, int height, DWORD extended) {
        HWND window = CreateWindowExW(extended, windowClass.lpszClassName, title, WS_OVERLAPPEDWINDOW, x, y, width, height, nullptr, nullptr, windowClass.hInstance, &state);
        SetTimer(window, kRepaint, 33, nullptr);
        return window;
    };
    WindowState first{options, options.color}, second{options, kSecondColor};
    HWND window = create(options.title.c_str(), first, options.x, options.y, options.width, options.height, options.topmost ? WS_EX_TOPMOST : 0);
    ShowWindow(window, options.minimized ? SW_SHOWMINNOACTIVE : options.activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (options.secondWindow) ShowWindow(create(L"Second window", second, options.x + options.width + 20, options.y + 60, 420, 300, 0), SW_SHOWNOACTIVATE);
    const std::pair<Timer, double> events[] = {{kClose, options.closeAt}, {kResize, options.resizeAt}, {kMinimize, options.minimizeAt}, {kHide, options.hideAt}, {kOpenPopup, options.popupAt}, {kOpenMenu, options.menuAt}};
    for (auto& [timer, seconds] : events)
        if (seconds > 0) SetTimer(window, timer, (UINT)(seconds * 1000), nullptr);
    onReady(window);

    std::atomic<bool> stop{false};
    std::thread tone;
    if (options.toneHz > 0) tone = std::thread([&] { PlayTone(options, stop); });
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    stop = true;
    if (tone.joinable()) tone.join();
}
