#include "session/shutdown_guard.h"

ShutdownGuard::ShutdownGuard(std::function<void()> onShutdown) : onShutdown_(std::move(onShutdown)) {
    winrt::handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    thread_ = std::thread([this, event = ready.get()] { Run(event); });
    WaitForSingleObject(ready.get(), INFINITE);
}

ShutdownGuard::~ShutdownGuard() {
    if (window_) PostMessageW(window_, WM_CLOSE, 0, 0);
    thread_.join();
}

void ShutdownGuard::Run(HANDLE ready) {
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"AppRecorderOpen.Recorder";
    RegisterClassW(&windowClass);
    // A message-only window would not get the messages.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"AppRecorder", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, windowClass.hInstance, this);
    const bool created = window_ != nullptr;
    SetEvent(ready);
    MSG message;
    while (created && GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
}

LRESULT CALLBACK ShutdownGuard::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lParam)->lpCreateParams);
    auto* self = (ShutdownGuard*)GetWindowLongPtrW(window, GWLP_USERDATA);
    switch (message) {
    case WM_QUERYENDSESSION:
        ShutdownBlockReasonCreate(window, L"Saving the recording");
        self->onShutdown_();
        ShutdownBlockReasonDestroy(window);
        return TRUE;
    case WM_ENDSESSION:
        if (wParam) self->onShutdown_();
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
