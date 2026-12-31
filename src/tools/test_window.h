// A window with a known color, a tone and scripted events, for checking recordings without touching other applications.
#pragma once
#include "core/win.h"

#include <cstdint>
#include <functional>
#include <string>

struct TestWindowOptions {
    std::wstring title = L"AppRecorder test window";
    uint32_t color = 0xC82828;
    int x = 100, y = 100, width = 640, height = 360;
    double toneHz = 0, amplitude = 0.15;
    bool continuousTone = false;             // otherwise 1 s on, 1 s off
    bool topmost = false, activate = false, minimized = false;
    bool secondWindow = false;               // yellow, to the right of the first one
    // Seconds after the start; 0 = never.
    double closeAt = 0, resizeAt = 0, minimizeAt = 0, hideAt = 0, popupAt = 0, menuAt = 0;
};
// Shows the window and returns when it is closed. onReady runs once the window exists.
void RunTestWindow(const TestWindowOptions& options, const std::function<void(HWND)>& onReady);
