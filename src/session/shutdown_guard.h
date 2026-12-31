// Notices that the user signs out or Windows shuts down. A console program that loads user32 gets no console event for
// it, only window messages, so this keeps a hidden window on a thread of its own.
#pragma once
#include "core/win.h"

#include <functional>
#include <thread>

class ShutdownGuard {
public:
    // Windows waits while onShutdown runs; it is called on the thread of the window.
    explicit ShutdownGuard(std::function<void()> onShutdown);
    ShutdownGuard(const ShutdownGuard&) = delete;
    ShutdownGuard& operator=(const ShutdownGuard&) = delete;
    ~ShutdownGuard();

private:
    void Run(HANDLE ready);
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    std::function<void()> onShutdown_;
    HWND window_ = nullptr;
    std::thread thread_;
};
