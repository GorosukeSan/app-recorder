#include "core/window_list.h"

#include "core/process.h"
#include "core/text.h"

#include <dwmapi.h>

#include <algorithm>
#include <cwchar>

std::wstring WindowInfo::AppName() const {
    std::wstring name = process;
    if (Lower(name).ends_with(L".exe")) name.resize(name.size() - 4);
    return name.empty() ? L"window" : name;
}

RECT VisibleFrame(HWND window) {
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) GetWindowRect(window, &rect);
    return rect;
}

bool IsCloaked(HWND window) {
    DWORD cloaked = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return cloaked != 0;
}

bool DescribeWindow(HWND window, WindowInfo& out) {
    if (!IsWindow(window)) return false;
    out.hwnd = window;
    GetWindowThreadProcessId(window, &out.pid);
    wchar_t text[1024];
    out.title.assign(text, GetWindowTextW(window, text, (int)std::size(text)));
    out.className.assign(text, GetClassNameW(window, text, (int)std::size(text)));
    out.process = ProcessName(out.pid);
    out.minimized = IsIconic(window) != FALSE;
    out.foreground = GetForegroundWindow() == window;
    out.rect = VisibleFrame(window);
    return true;
}

static bool IsCapturableTopLevel(HWND window) {
    return IsWindowVisible(window) && GetAncestor(window, GA_ROOT) == window && !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) &&
           GetWindowTextLengthW(window) > 0 && !IsCloaked(window);
}

std::vector<WindowInfo> ListWindows() {
    std::vector<WindowInfo> out;
    EnumWindows([](HWND window, LPARAM list) -> BOOL {
        WindowInfo info;
        if (IsCapturableTopLevel(window) && DescribeWindow(window, info) && info.pid != GetCurrentProcessId())
            reinterpret_cast<std::vector<WindowInfo>*>(list)->push_back(std::move(info));
        return TRUE;
    }, (LPARAM)&out);
    return out;
}

JsonObject WindowJson(const WindowInfo& w) {
    return JsonObject()
        .Text("hwnd", HandleText(w.hwnd)).Int("pid", w.pid).Text("process", w.process).Text("title", w.title).Text("class", w.className)
        .Int("x", w.rect.left).Int("y", w.rect.top).Int("width", w.Width()).Int("height", w.Height())
        .Bool("minimized", w.minimized).Bool("foreground", w.foreground);
}

std::optional<WindowInfo> FindTarget(const TargetQuery& query, std::string& error) {
    if (!query.hwnd.empty()) {
        WindowInfo window;
        if (DescribeWindow((HWND)(uintptr_t)std::wcstoull(query.hwnd.c_str(), nullptr, 0), window)) return window;
        error = "no window with hwnd " + Utf8(query.hwnd);
        return std::nullopt;
    }
    if (!query.pid && query.process.empty() && query.title.empty()) {
        error = "specify a target: --hwnd, --pid, --process or --title";
        return std::nullopt;
    }
    std::wstring process = Lower(query.process);
    if (!process.empty() && !process.ends_with(L".exe")) process += L".exe";
    auto matches = ListWindows();
    std::erase_if(matches, [&](const WindowInfo& w) {
        return (query.pid && w.pid != query.pid) || (!process.empty() && Lower(w.process) != process) || !ContainsNoCase(w.title, query.title);
    });
    if (matches.empty()) {
        error = "no visible window matches the target";
        return std::nullopt;
    }
    auto open = std::find_if(matches.begin(), matches.end(), [](auto& w) { return !w.minimized; });
    return open != matches.end() ? *open : matches.front();
}
