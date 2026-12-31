#pragma once
#include "core/json.h"
#include "core/win.h"

#include <optional>
#include <string>
#include <vector>

struct WindowInfo {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring title, process, className;
    RECT rect{};  // visible frame in physical pixels
    bool minimized = false;
    bool foreground = false;

    int Width() const { return rect.right - rect.left; }
    int Height() const { return rect.bottom - rect.top; }
    std::wstring AppName() const;  // process name without .exe; "window" when it is unknown
};

struct TargetQuery {  // the given parts must all match
    std::wstring hwnd, process, title;
    DWORD pid = 0;
};

RECT VisibleFrame(HWND window);  // without the invisible resize borders
bool IsCloaked(HWND window);     // on another virtual desktop, or a suspended app
bool DescribeWindow(HWND window, WindowInfo& out);
std::vector<WindowInfo> ListWindows();  // capturable top-level windows, topmost first
JsonObject WindowJson(const WindowInfo& window);
std::optional<WindowInfo> FindTarget(const TargetQuery& query, std::string& error);
