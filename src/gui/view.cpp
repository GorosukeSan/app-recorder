#include "gui/view.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <format>

const wchar_t* const kModeIds[3] = {L"window", L"foreground", L"composite"};

namespace {
constexpr const wchar_t* kModeNames[] = {L"Window only", L"Window with menus and pop-ups", L"All windows of the application"};
constexpr double kStatusPart = 120, kApplicationColumn = 110, kSizeColumn = 84;

int HeightOf(HWND window) {
    RECT rect{};
    GetWindowRect(window, &rect);
    return rect.bottom - rect.top;
}

bool IsEdit(int id) { return id == IDC_FILTER || id == IDC_MARGIN || id == IDC_FOLDER || id == IDC_LIMIT; }
bool IsCombo(int id) { return id == IDC_MODE || id == IDC_CANVAS || id == IDC_FPS; }

std::wstring SizeText(const WindowInfo& window) { return window.minimized ? L"Minimized" : std::format(L"{} \u00D7 {}", window.Width(), window.Height()); }
}  // namespace

HWND View::Add(const wchar_t* className, const wchar_t* text, DWORD style, int id, DWORD extendedStyle) const {
    return CreateWindowExW(extendedStyle, className, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window_, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
}

void View::Create(HWND window) {
    window_ = window;
    // The order is the tab order, and a label names the control created right after it for screen readers.
    auto label = [&](const wchar_t* text, int id, DWORD style = 0) { Add(WC_STATICW, text, SS_LEFT | style, id); };
    auto edit = [&](int id, int limit, DWORD style = 0) { Edit_LimitText(Add(WC_EDITW, L"", ES_AUTOHSCROLL | WS_TABSTOP | style, id, WS_EX_CLIENTEDGE), limit); };
    auto check = [&](const wchar_t* text, int id) { Add(WC_BUTTONW, text, BS_AUTOCHECKBOX | WS_TABSTOP, id); };
    auto push = [&](const wchar_t* text, int id, DWORD style = BS_PUSHBUTTON) { Add(WC_BUTTONW, text, style | WS_TABSTOP, id); };
    auto group = [&](const wchar_t* text, int id) { Add(WC_BUTTONW, text, BS_GROUPBOX, id); };
    auto combo = [&](int id, DWORD style, std::initializer_list<const wchar_t*> items) {
        HWND box = Add(WC_COMBOBOXW, L"", style | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, id);
        for (auto* item : items) ComboBox_AddString(box, item);
    };

    label(L"&Window to record:", IDC_LIST_LABEL);
    HWND list = Add(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, IDC_LIST, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    int index = 0;
    for (const wchar_t* title : {L"Title", L"Application", L"Size"}) {
        LVCOLUMNW column{LVCF_TEXT | LVCF_WIDTH};
        column.pszText = const_cast<wchar_t*>(title);
        column.cx = 80;
        ListView_InsertColumn(list, index++, &column);
    }
    label(L"F&ilter:", IDC_FILTER_LABEL);
    edit(IDC_FILTER, 200);
    push(L"R&efresh", IDC_REFRESH);

    check(L"Show &preview", IDC_SHOW_PREVIEW);
    Add(WC_STATICW, L"", SS_RIGHT, IDC_PREVIEW_SIZE);
    Add(WC_STATICW, L"Preview", SS_OWNERDRAW, IDC_PREVIEW);

    group(L"Capture", IDC_CAPTURE_GROUP);
    label(L"Capture &mode:", IDC_MODE_LABEL);
    combo(IDC_MODE, CBS_DROPDOWNLIST, {kModeNames[0], kModeNames[1], kModeNames[2]});
    label(L"Canvas si&ze:", IDC_CANVAS_LABEL);
    combo(IDC_CANVAS, CBS_DROPDOWN, {L"auto", L"1280x720", L"1920x1080", L"2560x1440", L"3840x2160"});
    label(L"Mar&gin:", IDC_MARGIN_LABEL);
    edit(IDC_MARGIN, 4, ES_NUMBER);
    label(L"Frame &rate:", IDC_FPS_LABEL);
    combo(IDC_FPS, CBS_DROPDOWN, {L"15", L"24", L"30", L"60"});
    check(L"Record so&und", IDC_SOUND);
    check(L"Include mouse &cursor", IDC_CURSOR);
    push(L"Ad&vanced...", IDC_ADVANCED);

    group(L"Output", IDC_OUTPUT_GROUP);
    label(L"&Folder:", IDC_FOLDER_LABEL);
    edit(IDC_FOLDER, 1000);
    push(L"&Browse...", IDC_BROWSE);
    label(L"Stop &after:", IDC_LIMIT_LABEL);
    edit(IDC_LIMIT, 7);
    label(L"seconds (0 = no limit)", IDC_LIMIT_UNIT);
    label(L"Also save:", IDC_EXTRAS_LABEL);
    check(L"Smaller cop&y", IDC_SMALL_COPY);
    check(L"Contact s&heet", IDC_SHEET);

    push(L"&Start recording", IDC_START, BS_DEFPUSHBUTTON);
    push(L"S&top", IDC_STOP);
    label(L"", IDC_STATE, SS_ENDELLIPSIS | SS_NOPREFIX);
    label(L"", IDC_DETAIL, SS_ENDELLIPSIS | SS_NOPREFIX);
    push(L"&Open folder", IDC_OPEN_FOLDER);
    push(L"P&lay last", IDC_PLAY);
    Add(STATUSCLASSNAMEW, L"", SBARS_SIZEGRIP | SBARS_TOOLTIPS, IDC_STATUS_BAR);
    Check(IDC_SHOW_PREVIEW, true);
}

void View::SetDpi(UINT dpi) {
    dpi_ = dpi;
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    UniqueGdi<HFONT> font(CreateFontIndirectW(&metrics.lfMessageFont));
    metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
    UniqueGdi<HFONT> bold(CreateFontIndirectW(&metrics.lfMessageFont));

    HDC dc = GetDC(window_);
    HGDIOBJ old = SelectObject(dc, font.get());
    TEXTMETRICW text{};
    GetTextMetricsW(dc, &text);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    unit_ = text.tmHeight / 15.0;

    for (HWND child = GetWindow(window_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        int id = GetDlgCtrlID(child);
        SetWindowFont(child, id == IDC_START || id == IDC_STATE ? bold.get() : font.get(), FALSE);
    }
    font_ = std::move(font);  // the old fonts go away only after no control uses them
    bold_ = std::move(bold);
    Arrange();
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void View::Arrange() {
    RECT client;
    GetClientRect(window_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    HWND bar = Item(IDC_STATUS_BAR);
    SendMessageW(bar, WM_SIZE, 0, 0);
    int part = (int)std::lround(kStatusPart * unit_), grip = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi_);
    const int edges[] = {std::max<int>(0, client.right - 2 * part - grip), std::max<int>(0, client.right - part - grip), -1};
    SendMessageW(bar, SB_SETPARTS, std::size(edges), (LPARAM)edges);

    auto rects = LayoutMainWindow({client.right, client.bottom - HeightOf(bar)}, unit_);
    const int fieldHeight = HeightOf(Item(IDC_MODE));
    HDWP positions = BeginDeferWindowPos((int)rects.size());
    for (auto& [id, r] : rects) {
        HWND item = Item(id);
        int top = r.top, height = r.bottom - r.top;
        if (IsCombo(id) || IsEdit(id)) {
            // Windows chooses the height of a combo box; text fields get the same one.
            top += (height - fieldHeight) / 2;
            height = IsCombo(id) ? (int)std::lround(200 * unit_) : fieldHeight;  // for a combo box: with the open list
        }
        positions = DeferWindowPos(positions, item, nullptr, r.left, top, r.right - r.left, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    }
    EndDeferWindowPos(positions);

    HWND list = Item(IDC_LIST);
    int application = (int)std::lround(kApplicationColumn * unit_), size = (int)std::lround(kSizeColumn * unit_);
    RECT inside;
    GetClientRect(list, &inside);
    bool scrolls = (GetWindowLongW(list, GWL_STYLE) & WS_VSCROLL) != 0;  // room is kept for a scroll bar that may appear
    ListView_SetColumnWidth(list, 0, inside.right - application - size - (scrolls ? 0 : GetSystemMetricsForDpi(SM_CXVSCROLL, dpi_)));
    ListView_SetColumnWidth(list, 1, application);
    ListView_SetColumnWidth(list, 2, size);
    // Leaving a combo box resized selects its text.
    for (int id : {IDC_CANVAS, IDC_FPS}) ComboBox_SetEditSel(Item(id), 0, 0);
}

SIZE View::WindowSize(LayoutSize client) const {
    RECT rect{0, 0, (LONG)std::lround(client.width * unit_), (LONG)std::lround(client.height * unit_) + HeightOf(Item(IDC_STATUS_BAR))};
    AdjustWindowRectExForDpi(&rect, GetWindowLongW(window_, GWL_STYLE), FALSE, GetWindowLongW(window_, GWL_EXSTYLE), dpi_);
    return {rect.right - rect.left, rect.bottom - rect.top};
}

LayoutSize View::ClientSize() const {
    RECT client;
    GetClientRect(window_, &client);
    return {std::round(client.right / unit_), std::round((client.bottom - HeightOf(Item(IDC_STATUS_BAR))) / unit_)};
}

std::wstring View::Text(int id) const {
    HWND item = Item(id);
    std::wstring text(GetWindowTextLengthW(item), L'\0');
    GetWindowTextW(item, text.data(), (int)text.size() + 1);
    return text;
}
void View::SetText(int id, const std::wstring& text) const {
    if (Text(id) != text) SetWindowTextW(Item(id), text.c_str());
}
bool View::Checked(int id) const { return Button_GetCheck(Item(id)) == BST_CHECKED; }
void View::Check(int id, bool on) const { Button_SetCheck(Item(id), on ? BST_CHECKED : BST_UNCHECKED); }
void View::Enable(int id, bool on) const { EnableWindow(Item(id), on); }

void View::ShowWindows(const std::vector<WindowInfo>& windows, HWND selected) {
    HWND list = Item(IDC_LIST);
    auto setText = [&](int row, int column, const std::wstring& text) {
        wchar_t shown[1024] = L"";
        ListView_GetItemText(list, row, column, shown, (int)std::size(shown));
        if (text != shown) ListView_SetItemText(list, row, column, const_cast<wchar_t*>(text.c_str()));
    };
    bool sameRows = std::equal(windows.begin(), windows.end(), listed_.begin(), listed_.end(), [](auto& window, HWND row) { return window.hwnd == row; });
    int top = ListView_GetTopIndex(list);
    SetWindowRedraw(list, FALSE);
    if (!sameRows) {
        ListView_DeleteAllItems(list);
        listed_.clear();
    }
    for (int row = 0; row < (int)windows.size(); ++row) {
        if (!sameRows) {
            LVITEMW item{LVIF_TEXT};
            item.iItem = row;
            item.pszText = const_cast<wchar_t*>(L"");
            ListView_InsertItem(list, &item);
            listed_.push_back(windows[row].hwnd);
        }
        setText(row, 0, windows[row].title);
        setText(row, 1, windows[row].process);
        setText(row, 2, SizeText(windows[row]));
        UINT state = windows[row].hwnd == selected ? LVIS_SELECTED | LVIS_FOCUSED : 0;
        if ((ListView_GetItemState(list, row, LVIS_SELECTED) != 0) != (state != 0)) ListView_SetItemState(list, row, state, LVIS_SELECTED | LVIS_FOCUSED);
    }
    if (!sameRows && !windows.empty()) {  // stay at the same place of the list
        ListView_EnsureVisible(list, (int)windows.size() - 1, FALSE);
        ListView_EnsureVisible(list, std::min(top, (int)windows.size() - 1), FALSE);
    }
    SetWindowRedraw(list, TRUE);
    InvalidateRect(list, nullptr, TRUE);
}

HWND View::SelectedWindow() const {
    int row = ListView_GetNextItem(Item(IDC_LIST), -1, LVNI_SELECTED);
    return row >= 0 && row < (int)listed_.size() ? listed_[row] : nullptr;
}

bool View::Select(HWND window) const {
    auto row = std::find(listed_.begin(), listed_.end(), window);
    if (row == listed_.end()) return false;
    HWND list = Item(IDC_LIST);
    int index = (int)(row - listed_.begin());
    ListView_SetItemState(list, index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(list, index, FALSE);
    return true;
}

void View::SetStatusPart(int part, const std::wstring& text) const {
    HWND bar = Item(IDC_STATUS_BAR);
    std::wstring shown(LOWORD(SendMessageW(bar, SB_GETTEXTLENGTHW, part, 0)), L'\0');
    SendMessageW(bar, SB_GETTEXTW, part, (LPARAM)shown.data());
    if (shown == text) return;
    SendMessageW(bar, SB_SETTEXTW, part, (LPARAM)text.c_str());
    SendMessageW(bar, SB_SETTIPTEXTW, part, (LPARAM)text.c_str());  // shown when the text does not fit
}

void View::SetMessage(const std::wstring& text, bool problem) {
    HICON icon = nullptr;
    if (problem) LoadIconWithScaleDown(nullptr, IDI_WARNING, GetSystemMetricsForDpi(SM_CXSMICON, dpi_), GetSystemMetricsForDpi(SM_CYSMICON, dpi_), &icon);
    HICON old = (HICON)SendMessageW(Item(IDC_STATUS_BAR), SB_GETICON, 0, 0);
    SendMessageW(Item(IDC_STATUS_BAR), SB_SETICON, 0, (LPARAM)icon);
    if (old) DestroyIcon(old);
    SetStatusPart(0, text);
}

void View::ShowPicture(Image picture) {
    if (picture.Empty() && picture_.Empty()) return;
    picture_ = std::move(picture);
    InvalidateRect(Item(IDC_PREVIEW), nullptr, FALSE);
}

SIZE View::PreviewSize() const {
    RECT rect;
    GetClientRect(Item(IDC_PREVIEW), &rect);
    return {rect.right - 2, rect.bottom - 2};  // without the frame
}

void View::DrawPreview(const DRAWITEMSTRUCT& item) const {
    // The edges that Windows offers for a static control are nearly invisible at the right and the bottom.
    FrameRect(item.hDC, &item.rcItem, GetSysColorBrush(COLOR_WINDOWFRAME));
    RECT area = item.rcItem;
    InflateRect(&area, -1, -1);
    if (picture_.Empty()) {
        FillRect(item.hDC, &area, GetSysColorBrush(COLOR_WINDOW));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, GetSysColor(COLOR_WINDOWTEXT));
        RECT text = area;
        const wchar_t* hint = !Checked(IDC_SHOW_PREVIEW) ? L"Preview is off" : SelectedWindow() ? L"No picture from this window" : L"Choose a window to see a preview";
        DrawTextW(item.hDC, hint, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    int x = (area.left + area.right - picture_.width) / 2, y = (area.top + area.bottom - picture_.height) / 2;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(info.bmiHeader), picture_.width, -picture_.height, 1, 32};
    SetDIBitsToDevice(item.hDC, x, y, picture_.width, picture_.height, 0, 0, 0, picture_.height, picture_.pixels.data(), &info, DIB_RGB_COLORS);
    ExcludeClipRect(item.hDC, x, y, x + picture_.width, y + picture_.height);
    FillRect(item.hDC, &area, GetSysColorBrush(COLOR_WINDOW));
    SelectClipRgn(item.hDC, nullptr);
}
