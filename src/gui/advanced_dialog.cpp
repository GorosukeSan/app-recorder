#include "gui/advanced_dialog.h"

#include "core/text.h"
#include "core/values.h"
#include "gui/resource.h"
#include "session/record_options.h"

#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <iterator>

namespace {
constexpr const wchar_t* kLayoutIds[] = {L"", L"fixed", L"fit"};
constexpr const wchar_t* kLayoutNames[] = {L"Automatic (depends on the capture mode)", L"Fixed: actual size, by screen position", L"Fit: scaled to the canvas"};

struct Field { int id; const wchar_t* key; const wchar_t* fallback; };
constexpr Field kFields[] = {
    {IDC_BACKGROUND, L"background", L"#000000"},
    {IDC_SMALL_SIZE, L"compressed_max_mb", L"25"},
    {IDC_SMALL_HEIGHT, L"compressed_height", L"1080"},
    {IDC_SHEET_SPEC, L"sheet_spec", kDefaultSheetSpec},
};

std::wstring ItemText(HWND dialog, int id) {
    wchar_t text[512];
    return {text, GetDlgItemTextW(dialog, id, text, (int)std::size(text))};
}

std::wstring Value(const Settings& settings, const std::wstring& key, const std::wstring& fallback) {
    auto it = settings.find(key);
    return it == settings.end() || it->second.empty() ? fallback : it->second;
}

void Fill(HWND dialog, const Settings& settings) {
    HWND layout = GetDlgItem(dialog, IDC_LAYOUT);
    for (auto* name : kLayoutNames) ComboBox_AddString(layout, name);
    auto chosen = std::find(std::begin(kLayoutIds), std::end(kLayoutIds), Value(settings, L"layout", L""));
    ComboBox_SetCurSel(layout, chosen == std::end(kLayoutIds) ? 0 : (int)(chosen - std::begin(kLayoutIds)));
    CheckDlgButton(dialog, IDC_FOLLOW_FRONT, Value(settings, L"follow_front", L"false") == L"true");
    for (auto& field : kFields) SetDlgItemTextW(dialog, field.id, Value(settings, field.key, field.fallback).c_str());
}

// Shows what is wrong next to the field instead of closing.
bool Accept(HWND dialog, Settings& settings) {
    Settings edited = settings;
    for (auto& field : kFields) {
        std::wstring text = Trim(ItemText(dialog, field.id));
        if (text.empty()) text = field.fallback;
        std::string error;
        if (!CheckValue(*SettingOption(field.key), text, error)) {
            std::wstring message = Wide(error.substr(error.find("expected")));
            message[0] = L'E';
            EDITBALLOONTIP tip{sizeof(tip), L"This value cannot be used", message.c_str(), TTI_NONE};
            SetFocus(GetDlgItem(dialog, field.id));
            Edit_ShowBalloonTip(GetDlgItem(dialog, field.id), &tip);
            return false;
        }
        edited[field.key] = text;
    }
    edited[L"layout"] = kLayoutIds[std::max(0, ComboBox_GetCurSel(GetDlgItem(dialog, IDC_LAYOUT)))];
    edited[L"follow_front"] = IsDlgButtonChecked(dialog, IDC_FOLLOW_FRONT) ? L"true" : L"false";
    settings = std::move(edited);
    return true;
}

void ChooseBackground(HWND dialog) {
    static COLORREF custom[16] = {};
    uint32_t rgb = 0;
    ReadColor(ItemText(dialog, IDC_BACKGROUND), rgb);
    CHOOSECOLORW choice{sizeof(choice)};
    choice.hwndOwner = dialog;
    choice.rgbResult = RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    choice.lpCustColors = custom;
    choice.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&choice)) return;
    COLORREF color = choice.rgbResult;
    SetDlgItemTextW(dialog, IDC_BACKGROUND, ColorText(GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color)).c_str());
}

void DrawSwatch(HWND dialog, const DRAWITEMSTRUCT& item) {
    uint32_t rgb = 0;
    bool valid = ReadColor(ItemText(dialog, IDC_BACKGROUND), rgb);
    UniqueGdi<HBRUSH> brush(CreateSolidBrush(valid ? RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255) : GetSysColor(COLOR_BTNFACE)));
    FillRect(item.hDC, &item.rcItem, brush.get());
    FrameRect(item.hDC, &item.rcItem, GetSysColorBrush(COLOR_WINDOWTEXT));
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dialog, DWLP_USER, lParam);
        Fill(dialog, *(Settings*)lParam);
        return TRUE;
    case WM_DRAWITEM: DrawSwatch(dialog, *(DRAWITEMSTRUCT*)lParam); return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDOK:
            if (Accept(dialog, *(Settings*)GetWindowLongPtrW(dialog, DWLP_USER))) EndDialog(dialog, IDOK);
            return TRUE;
        case IDCANCEL: EndDialog(dialog, IDCANCEL); return TRUE;
        case IDC_CHOOSE_COLOR: ChooseBackground(dialog); return TRUE;
        case IDC_BACKGROUND:
            if (HIWORD(wParam) == EN_CHANGE) InvalidateRect(GetDlgItem(dialog, IDC_SWATCH), nullptr, FALSE);
            return TRUE;
        }
    }
    return FALSE;
}
}  // namespace

bool ShowAdvancedDialog(HWND owner, Settings& settings) {
    return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_ADVANCED), owner, DialogProc, (LPARAM)&settings) == IDOK;
}
