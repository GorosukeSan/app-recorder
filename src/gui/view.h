// Controls of the main window: creation, fonts, placement, and typed access to what they show. No behavior.
#pragma once
#include "capture/image.h"
#include "core/window_list.h"
#include "gui/layout.h"
#include "gui/resource.h"

#include <string>
#include <vector>

extern const wchar_t* const kModeIds[3];

class View {
public:
    void Create(HWND window);
    void SetDpi(UINT dpi);  // new fonts and layout
    void Arrange();
    double Unit() const { return unit_; }
    SIZE WindowSize(LayoutSize client) const;  // outer size for a client size in layout units
    LayoutSize ClientSize() const;             // in layout units, without the status bar

    HWND Item(int id) const { return GetDlgItem(window_, id); }
    std::wstring Text(int id) const;
    void SetText(int id, const std::wstring& text) const;  // leaves unchanged text alone, so nothing flickers
    bool Checked(int id) const;
    void Check(int id, bool on) const;
    void Enable(int id, bool on) const;

    void ShowWindows(const std::vector<WindowInfo>& windows, HWND selected);
    HWND SelectedWindow() const;
    bool Select(HWND window) const;  // false when it is not in the list
    void SetMessage(const std::wstring& text, bool problem);
    void SetElapsed(const std::wstring& text) const { SetStatusPart(1, text); }
    void SetFreeSpace(const std::wstring& text) const { SetStatusPart(2, text); }

    void ShowPicture(Image picture);
    SIZE PreviewSize() const;
    void DrawPreview(const DRAWITEMSTRUCT& item) const;

private:
    HWND Add(const wchar_t* className, const wchar_t* text, DWORD style, int id, DWORD extendedStyle = 0) const;
    void SetStatusPart(int part, const std::wstring& text) const;

    HWND window_ = nullptr;
    UINT dpi_ = 96;
    double unit_ = 1;
    UniqueGdi<HFONT> font_, bold_;
    std::vector<HWND> listed_;
    Image picture_;
};
