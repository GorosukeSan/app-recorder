#include "gui/main_window.h"

#include "core/files.h"
#include "core/text.h"
#include "gui/advanced_dialog.h"
#include "session/record_options.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <thread>

namespace {
constexpr UINT kStartedMessage = WM_APP + 1, kPictureMessage = WM_APP + 2;
enum Timer : UINT_PTR { kPreviewTimer = 1, kStatusTimer, kListTimer, kSaveTimer };
constexpr double kLowSpace = 5e9;
constexpr const wchar_t* kAdvancedKeys[] = {L"layout", L"follow_front", L"background", L"compressed_max_mb", L"compressed_height", L"sheet_spec"};
constexpr const wchar_t* kPreviewKeys[] = {L"mode", L"canvas", L"layout", L"margin", L"background", L"follow_front", L"cursor"};

struct TextField { const wchar_t* key; int id; const wchar_t* label; };
constexpr TextField kTextFields[] = {
    {L"canvas", IDC_CANVAS, L"Canvas size"}, {L"margin", IDC_MARGIN, L"Margin"}, {L"fps", IDC_FPS, L"Frame rate"},
    {L"max_seconds", IDC_LIMIT, L"Stop after"}, {L"out_dir", IDC_FOLDER, L"Folder"}};
struct CheckField { const wchar_t* key; int id; };
constexpr CheckField kCheckFields[] = {{L"audio", IDC_SOUND}, {L"cursor", IDC_CURSOR}, {L"compressed", IDC_SMALL_COPY}, {L"sheet", IDC_SHEET}};
constexpr int kLockedControls[] = {IDC_LIST, IDC_FILTER, IDC_REFRESH, IDC_MODE, IDC_CANVAS, IDC_MARGIN, IDC_FPS, IDC_SOUND, IDC_CURSOR, IDC_ADVANCED,
                                   IDC_FOLDER, IDC_BROWSE, IDC_LIMIT, IDC_SMALL_COPY, IDC_SHEET};

const wchar_t* BoolText(bool on) { return on ? L"true" : L"false"; }
std::wstring TimeText(double seconds) {
    int s = (int)seconds;
    return std::format(L"{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60);
}
std::wstring FileName(const std::wstring& path) { return path.substr(path.find_last_of(L'\\') + 1); }
std::wstring MegabyteText(double bytes) { return std::format(L"{:.1f} MB", bytes / 1e6); }

// Explains the first field that cannot be used.
const TextField* FindProblem(const Settings& values, std::wstring& message) {
    for (auto& field : kTextFields) {
        std::string error;
        if (CheckValue(*SettingOption(field.key), values.at(field.key), error)) continue;
        message = std::wstring(field.label) + L": " + Wide(error.substr(std::min(error.size(), error.find("expected")))) + L".";
        return &field;
    }
    return nullptr;
}

bool CanWriteTo(const std::wstring& folder) {
    CreateFolders(folder);
    std::wstring probe = folder + L"\\.apprecorder-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    return true;
}

std::optional<double> FreeSpace(std::wstring folder) {
    for (;;) {  // the folder may not exist yet; its parent is on the same drive
        ULARGE_INTEGER bytes;
        if (GetDiskFreeSpaceExW(folder.c_str(), &bytes, nullptr, nullptr)) return (double)bytes.QuadPart;
        size_t cut = folder.find_last_of(L'\\');
        if (cut == std::wstring::npos || cut + 1 == folder.size()) return std::nullopt;
        folder.resize(cut == 2 ? 3 : cut);
    }
}
}  // namespace

// ------------------------------------------------------------------ window
bool MainWindow::Create() {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{sizeof(windowClass)};
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = L"AppRecorderOpen.Main";
    LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_APP), LIM_LARGE, &windowClass.hIcon);
    LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_APP), LIM_SMALL, &windowClass.hIconSm);
    RegisterClassExW(&windowClass);
    CreateWindowExW(WS_EX_CONTROLPARENT, windowClass.lpszClassName, L"AppRecorder", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 700, nullptr, nullptr, instance, this);
    if (!window_) return false;

    bool damaged = SettingsAreDamaged();
    ShowSettings(LoadSettings());
    PlaceAtStart();
    view_.SetText(IDC_FILTER, options_.filter);
    lastOutput_ = LastFinishedOutput();
    SetPhase(Phase::Idle);
    RefreshList(true);
    UpdateFreeSpace();
    ShowMessage(damaged ? L"The settings file is damaged; unreadable settings use their defaults. The old file is kept when the settings are saved." : L"Choose a window, then start recording.", damaged);
    if (!options_.target.hwnd.empty() || !options_.target.process.empty() || !options_.target.title.empty() || options_.target.pid) {
        std::string error;
        if (auto target = FindTarget(options_.target, error)) Choose(target->hwnd);
        else ShowMessage(L"Window not found: " + Wide(error), true);
    }
    LookForOtherRecordings();
    preview_ = std::make_unique<PreviewWorker>(window_, kPictureMessage);
    SetTimer(window_, kPreviewTimer, 250, nullptr);
    SetTimer(window_, kStatusTimer, 500, nullptr);
    SetTimer(window_, kListTimer, 2000, nullptr);
    return true;
}

void MainWindow::PlaceAtStart() {
    view_.SetDpi(GetDpiForWindow(window_));
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT rect;
    GetWindowRect(window_, &rect);
    SIZE size = view_.WindowSize(size_);
    const RECT& work = monitor.rcWork;
    size.cx = std::min(size.cx, work.right - work.left);
    size.cy = std::min(size.cy, work.bottom - work.top);
    SetWindowPos(window_, nullptr, std::clamp(rect.left, work.left, work.right - size.cx), std::clamp(rect.top, work.top, work.bottom - size.cy), size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
}

int MainWindow::Run() {
    ShowWindow(window_, SW_SHOWDEFAULT);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN && message.wParam == VK_F5) {
            if (!Locked()) RefreshList(true);
            continue;
        }
        if (IsDialogMessageW(window_, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

LRESULT CALLBACK MainWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* created = (MainWindow*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        created->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)created);
    }
    auto* self = (MainWindow*)GetWindowLongPtrW(window, GWLP_USERDATA);
    return self ? self->OnMessage(message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT MainWindow::OnMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: view_.Create(window_); return 0;
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) view_.Arrange();
        return 0;
    case WM_EXITSIZEMOVE:
        if (!IsZoomed(window_)) size_ = view_.ClientSize();
        Edited();
        return 0;
    case WM_GETMINMAXINFO: {
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor);
        SIZE size = view_.WindowSize(kMinimumSize);
        ((MINMAXINFO*)lParam)->ptMinTrackSize = {std::min(size.cx, monitor.rcWork.right - monitor.rcWork.left), std::min(size.cy, monitor.rcWork.bottom - monitor.rcWork.top)};
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT& r = *(RECT*)lParam;
        view_.SetDpi(HIWORD(wParam));
        SetWindowPos(window_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED: view_.SetDpi(GetDpiForWindow(window_)); break;
    case WM_SYSCOLORCHANGE: SendMessageW(view_.Item(IDC_LIST), message, wParam, lParam); break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && GetFocus()) focus_ = GetFocus();
        break;
    case WM_SETFOCUS: SetFocus(focus_ && IsWindowEnabled(focus_) ? focus_ : view_.Item(Locked() ? IDC_STOP : IDC_LIST)); return 0;
    case DM_GETDEFID: return MAKELRESULT(Locked() ? IDC_STOP : IDC_START, DC_HASDEFID);
    case WM_DRAWITEM: view_.DrawPreview(*(DRAWITEMSTRUCT*)lParam); return TRUE;
    case WM_COMMAND: OnCommand(LOWORD(wParam), HIWORD(wParam)); return 0;
    case WM_NOTIFY: {
        auto& change = *(NMLISTVIEW*)lParam;
        if (change.hdr.idFrom == IDC_LIST && change.hdr.code == LVN_ITEMCHANGED && (change.uChanged & LVIF_STATE) && !filling_) UpdatePreview();
        return 0;
    }
    case WM_TIMER: OnTimer(wParam); return 0;
    case kStartedMessage: OnStarted(*std::unique_ptr<LaunchResult>((LaunchResult*)lParam)); return 0;
    case kPictureMessage: OnPicture(std::move(*std::unique_ptr<PreviewPicture>((PreviewPicture*)lParam))); return 0;
    case WM_QUERYENDSESSION: OnEndSession(); return TRUE;
    case WM_CLOSE: Close(); return 0;
    case WM_DESTROY:
        preview_.reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

void MainWindow::OnCommand(int id, int notification) {
    switch (id) {
    case IDC_START: Start(); return;
    case IDC_STOP: Stop(); return;
    case IDC_REFRESH: RefreshList(true); return;
    case IDC_ADVANCED: EditAdvanced(); return;
    case IDC_BROWSE: BrowseFolder(); return;
    case IDC_OPEN_FOLDER: OpenFolder(); return;
    case IDC_PLAY: PlayLast(); return;
    case IDC_SHOW_PREVIEW:
        UpdatePreview();
        InvalidateRect(view_.Item(IDC_PREVIEW), nullptr, FALSE);
        return;
    case IDC_FILTER:
        if (notification == EN_CHANGE) ApplyFilter();
        return;
    case IDC_MODE:
    case IDC_CANVAS:
    case IDC_FPS:
        if (notification == CBN_SELCHANGE || notification == CBN_EDITCHANGE) Edited();
        return;
    case IDC_MARGIN:
    case IDC_LIMIT:
    case IDC_FOLDER:
        if (notification == EN_CHANGE) Edited();
        return;
    case IDC_SOUND:
    case IDC_CURSOR:
    case IDC_SMALL_COPY:
    case IDC_SHEET: Edited(); return;
    }
}

void MainWindow::OnTimer(UINT_PTR timer) {
    switch (timer) {
    case kPreviewTimer: UpdatePreview(); break;
    case kStatusTimer: WatchRecording(); break;
    case kSaveTimer: Save(); break;
    case kListTimer:
        if (IsIconic(window_)) break;
        if (!Locked()) RefreshList(false);
        LookForOtherRecordings();
        ReloadIfChanged();
        UpdateFreeSpace();
        break;
    }
}

void MainWindow::Alert(const std::wstring& text) {
    ShowMessage(text, true);
    if (options_.dialogs) MessageBoxW(window_, text.c_str(), L"AppRecorder", MB_ICONWARNING);
}

// SetFocus would bring a window in the background to the front; there the focus moves when the user comes back.
void MainWindow::MoveFocus(int id) {
    focus_ = view_.Item(id);
    if (GetForegroundWindow() == window_) SetFocus(focus_);
}

// ------------------------------------------------------------------ settings
Settings MainWindow::ReadControls() const {
    Settings values = advanced_;
    values[L"mode"] = kModeIds[std::max(0, ComboBox_GetCurSel(view_.Item(IDC_MODE)))];
    for (auto& field : kTextFields) values[field.key] = Trim(view_.Text(field.id));
    for (auto& field : kCheckFields) values[field.key] = BoolText(view_.Checked(field.id));
    // An empty field means the default, as in a new installation.
    for (auto& [key, value] : WithDefaults({}))
        if (values[key].empty()) values[key] = value;
    values[L"gui_size"] = std::format(L"{:.0f}x{:.0f}", size_.width, size_.height);
    return values;
}

void MainWindow::ShowSettings(const Settings& settings) {
    Settings values = WithDefaults(settings);
    filling_ = true;
    for (int i = 0; i < 3; ++i)
        if (values[L"mode"] == kModeIds[i]) ComboBox_SetCurSel(view_.Item(IDC_MODE), i);
    for (auto& field : kTextFields) view_.SetText(field.id, values[field.key]);
    for (auto& field : kCheckFields) view_.Check(field.id, values[field.key] != L"false");
    for (auto* key : kAdvancedKeys) advanced_[key] = values[key];
    int width = 0, height = 0;
    if (swscanf_s(values[L"gui_size"].c_str(), L"%dx%d", &width, &height) == 2 && width < 8000 && height < 8000)
        size_ = {std::max<double>(width, kMinimumSize.width), std::max<double>(height, kMinimumSize.height)};
    shown_ = ReadControls();
    filling_ = false;
}

void MainWindow::Edited() {
    if (filling_) return;
    dirty_ = true;
    SetTimer(window_, kSaveTimer, 400, nullptr);  // after the last key press
}

void MainWindow::Save() {
    KillTimer(window_, kSaveTimer);
    Settings now = ReadControls();
    std::wstring message;
    if (FindProblem(now, message)) {  // would stop the CLI from working
        ShowMessage(message, true);
        return;
    }
    bool hadProblem = dirty_;
    Settings file = LoadSettings(), merged = MergeEdits(file, shown_, now);
    if ((merged != file || SettingsAreDamaged()) && !SaveSettings(merged)) {
        ShowMessage(L"Cannot save the settings: " + SettingsPath(), true);
        return;
    }
    shown_ = now;
    dirty_ = false;
    if (hadProblem && phase_ == Phase::Idle) ShowMessage(L"Settings saved.");
}

void MainWindow::ReloadIfChanged() {
    if (dirty_ || Locked() || SettingsAreDamaged()) return;
    Settings file = LoadSettings();
    Settings values = WithDefaults(file);
    values[L"gui_size"] = shown_[L"gui_size"];
    bool changed = std::any_of(shown_.begin(), shown_.end(), [&](auto& entry) { return values[entry.first] != entry.second; });
    if (changed) ShowSettings(values);
}

void MainWindow::UpdateFreeSpace() {
    std::wstring folder = Trim(view_.Text(IDC_FOLDER));
    auto space = FreeSpace(FullPath(folder.empty() ? DefaultOutputFolder(MediaFolder::Videos) : folder));
    if (!space) view_.SetFreeSpace(L"No such drive");
    else view_.SetFreeSpace(std::format(L"{}{:.0f} GB free", *space < kLowSpace ? L"\u26A0 Only " : L"", std::floor(*space / 1e9)));
}

void MainWindow::EditAdvanced() {
    if (!ShowAdvancedDialog(window_, advanced_)) return;
    Edited();
    UpdatePreview();
}

// ------------------------------------------------------------------ window list and preview
void MainWindow::RefreshList(bool sort) {
    std::vector<WindowInfo> current = ListWindows();
    if (!sort) {
        // Rows keep their place, so that nothing moves away under the pointer; new windows are added at the end.
        auto position = [&](const WindowInfo& window) {
            return std::find_if(windows_.begin(), windows_.end(), [&](auto& old) { return old.hwnd == window.hwnd; }) - windows_.begin();
        };
        std::stable_sort(current.begin(), current.end(), [&](auto& a, auto& b) { return position(a) < position(b); });
    }
    windows_ = std::move(current);
    ApplyFilter();
}

void MainWindow::ApplyFilter() {
    HWND selected = view_.SelectedWindow();
    std::wstring filter = Trim(view_.Text(IDC_FILTER));
    std::vector<WindowInfo> matching;
    std::copy_if(windows_.begin(), windows_.end(), std::back_inserter(matching), [&](auto& window) {
        return window.hwnd != window_ && (ContainsNoCase(window.title, filter) || ContainsNoCase(window.process, filter));
    });
    filling_ = true;
    view_.ShowWindows(matching, selected);
    filling_ = false;
    if (selected && !view_.SelectedWindow() && phase_ == Phase::Idle && !IsWindow(selected)) ShowMessage(L"The chosen window was closed. Choose another one.");
}

void MainWindow::Choose(HWND window) {
    if (!view_.Select(window)) {  // hidden by the filter
        view_.SetText(IDC_FILTER, L"");
        view_.Select(window);
    }
}

void MainWindow::UpdatePreview() {
    if (!preview_) return;
    std::optional<PreviewRequest> request;
    WindowInfo target;
    HWND selected = view_.SelectedWindow();
    if (!IsIconic(window_) && view_.Checked(IDC_SHOW_PREVIEW) && selected && DescribeWindow(selected, target)) {
        std::string error;
        Options options = OptionsFrom(ReadControls(), kPreviewKeys);
        bool valid = true;
        const OptionTable tables[] = {kSceneOptions};
        for (auto& [name, value] : options.Values()) valid = valid && CheckValue(*FindOption(tables, name), value, error);
        if (!valid) return;  // half-typed; the last picture stays
        if (auto scene = ReadSceneOptions(options, target, error)) {
            request = PreviewRequest{*scene, HandleText(selected), view_.PreviewSize()};
            for (auto& [name, value] : options.Values()) request->key += L" " + name + L"=" + value;
        }
    }
    std::wstring key = request ? request->key : L"";
    SIZE size = request ? request->size : SIZE{};
    if (key == previewKey_ && size.cx == previewSize_.cx && size.cy == previewSize_.cy) return;
    if (key != previewKey_) {
        view_.ShowPicture({});
        view_.SetText(IDC_PREVIEW_SIZE, L"");
    }
    previewKey_ = key;
    previewSize_ = size;
    preview_->Show(std::move(request));
}

void MainWindow::OnPicture(PreviewPicture picture) {
    if (picture.key != previewKey_) return;  // from before the last change
    view_.SetText(IDC_PREVIEW_SIZE, picture.image.Empty() ? L"" : std::format(L"{} \u00D7 {} pixels", picture.video.cx, picture.video.cy));
    view_.ShowPicture(std::move(picture.image));
}

// ------------------------------------------------------------------ recording
void MainWindow::SetPhase(Phase phase) {
    phase_ = phase;
    bool locked = Locked();
    HWND focus = GetFocus();
    for (int id : kLockedControls) view_.Enable(id, !locked);
    view_.Enable(IDC_START, !locked);
    view_.Enable(IDC_STOP, phase == Phase::Recording);
    view_.Enable(IDC_PLAY, !locked && !lastOutput_.empty());
    // A disabled control would keep the keyboard.
    if (focus && IsChild(window_, focus) && !IsWindowEnabled(focus)) MoveFocus(phase == Phase::Recording ? IDC_STOP : locked ? IDC_OPEN_FOLDER : IDC_START);
    if (phase == Phase::Idle) {
        view_.SetText(IDC_STATE, L"Ready");
        // Never empty: the two lines together stand level with the buttons.
        if (view_.Text(IDC_DETAIL).empty()) view_.SetText(IDC_DETAIL, lastOutput_.empty() ? L"Nothing recorded yet" : L"Last recording: " + FileName(lastOutput_));
        view_.SetElapsed(L"");
    } else if (phase == Phase::Starting) {
        view_.SetText(IDC_STATE, L"Starting...");
        view_.SetText(IDC_DETAIL, L"Waiting for the first picture");
    }
    SetWindowTextW(window_, phase == Phase::Recording ? L"Recording - AppRecorder" : L"AppRecorder");
}

void MainWindow::Start() {
    if (Locked()) return;
    WindowInfo target;
    HWND selected = view_.SelectedWindow();
    if (!selected || !DescribeWindow(selected, target)) return Alert(L"Choose the window to record in the list.");
    Settings values = ReadControls();
    if (target.minimized && values[L"mode"] != L"composite") return Alert(L"The chosen window is minimized. Restore it, then start again.");
    std::wstring message;
    if (auto* field = FindProblem(values, message)) {
        Alert(message);
        MoveFocus(field->id);
        return;
    }
    std::wstring folder = FullPath(values[L"out_dir"]);
    if (!CanWriteTo(folder)) return Alert(L"Cannot write to the folder: " + folder);
    Options options = OptionsFrom(values);
    std::string error;
    if (!ReadRecordConfig(options, target, error)) return Alert(Wide(error));
    Save();
    external_ = false;
    session_.clear();
    SetPhase(Phase::Starting);
    ShowMessage(L"Starting the recording...");
    std::thread([options, selected, window = window_] {
        auto result = std::make_unique<LaunchResult>(StartRecorder(options, selected));
        if (PostMessageW(window, kStartedMessage, 0, (LPARAM)result.get())) (void)result.release();
    }).detach();
}

void MainWindow::OnStarted(const LaunchResult& result) {
    if (!result.ok) {
        closeWhenSaved_ = false;
        view_.SetText(IDC_DETAIL, L"");
        SetPhase(Phase::Idle);
        Alert(L"The recording did not start: " + Wide(result.error));
        return;
    }
    session_ = result.id;
    lastOutput_ = result.session->Output();
    SetPhase(Phase::Recording);
    ShowMessage(L"Recording " + FileName(lastOutput_));
    if (closeWhenSaved_) Stop();
    WatchRecording();
}

void MainWindow::Stop() {
    if (phase_ != Phase::Recording) return;
    SetPhase(Phase::Saving);
    ShowMessage(L"Stopping and saving...");
    RequestStop(session_);  // WatchRecording sees the end
}

void MainWindow::WatchRecording() {
    if (session_.empty()) return;
    auto session = ReadSession(session_);
    if (!session) return;
    if (session->active) ShowProgress(*session);
    else OnFinished(*session);
}

void MainWindow::ShowProgress(const Session& session) {
    std::string state = session.State();
    if (state != "recording" && state != "starting") {
        if (phase_ != Phase::Saving) SetPhase(Phase::Saving);
        ShowMessage(state == "compressing" ? L"Writing the smaller copy... The recording itself is saved."
                    : state == "sheet"     ? L"Writing the contact sheet... The recording itself is saved."
                                           : L"Saving...");
    }
    double seconds = session.json.Number("elapsed_seconds"), sound = session.json.Number("audio_seconds");
    view_.SetText(IDC_STATE, (phase_ == Phase::Saving ? L"Saving  " : L"Recording  ") + TimeText(seconds));
    view_.SetText(IDC_DETAIL, std::format(L"{} \u00D7 {}, {}", (int)session.json.Number("width"), (int)session.json.Number("height"),
                                          sound > 0 ? std::format(L"sound {}", TimeText(sound)) : std::wstring(L"no sound")));
    view_.SetElapsed(L"Elapsed " + TimeText(seconds));
}

void MainWindow::LookForOtherRecordings() {
    if (phase_ != Phase::Idle) return;
    auto active = ActiveSessions();
    if (active.empty()) return;
    session_ = active[0].id;
    external_ = true;
    lastOutput_ = active[0].Output();
    SetPhase(Phase::Recording);
    ShowMessage(L"This recording was started elsewhere. Stop saves it: " + lastOutput_);
    ShowProgress(active[0]);
}

void MainWindow::OnFinished(const Session& session) {
    std::wstring output = session.Output();
    int64_t bytes = FileSize(output);
    if (bytes >= 0) lastOutput_ = output;
    session_.clear();
    external_ = false;
    double seconds = session.json.Number("elapsed_seconds");
    view_.SetText(IDC_DETAIL, std::format(L"Last recording: {}{}", TimeText(seconds), bytes >= 0 ? L", " + MegabyteText((double)bytes) : L""));
    SetPhase(Phase::Idle);

    bool close = std::exchange(closeWhenSaved_, false);
    if (session.State() != "finished") {
        std::string error = session.json.Text("error");
        Alert(L"The recording failed: " + (error.empty() ? L"the recorder ended unexpectedly. The file may not play." : Wide(error)));
        return;
    }
    std::string reason = session.json.Text("stop_reason");
    std::wstring text = (reason == "max_seconds" ? L"Time limit reached. Saved " : reason == "window_closed" ? L"The window was closed. Saved " : L"Saved ") + FileName(output);
    if (!session.json.Text("compressed_output").empty()) text += L", smaller copy " + MegabyteText(session.json.Number("compressed_size"));
    if (!session.json.Text("sheet_output").empty()) text += L", contact sheet";
    std::wstring problems;
    const double frames = session.json.Number("video_frames"), dropped = session.json.Number("dropped_frames");
    if (dropped > 0.05 * (frames + dropped)) problems += std::format(L"This PC was too slow for {:.0f} of {:.0f} frames. ", dropped, frames + dropped);
    if (auto warning = session.json.Text("warning"); !warning.empty()) problems += Wide(warning) + L". ";
    if (auto error = session.json.Text("audio_error"); !error.empty()) problems += L"Sound was not recorded: " + Wide(error) + L". ";
    if (auto error = session.json.Text("compressed_error"); !error.empty()) problems += L"No smaller copy: " + Wide(error) + L". ";
    if (auto error = session.json.Text("sheet_error"); !error.empty()) problems += L"No contact sheet: " + Wide(error) + L". ";
    ShowMessage(problems + text, !problems.empty());
    if (close) DestroyWindow(window_);
}

void MainWindow::OnEndSession() {
    if (session_.empty()) return;
    // Windows would end the recorder in the middle of the file.
    ShutdownBlockReasonCreate(window_, L"Saving the recording");
    RequestStop(session_);
    WaitForEnd(session_, 900);
    ShutdownBlockReasonDestroy(window_);
}

void MainWindow::Close() {
    if (dirty_) Save();
    if (phase_ == Phase::Idle || external_) {  // recordings of others go on
        DestroyWindow(window_);
        return;
    }
    if (phase_ == Phase::Saving) {
        closeWhenSaved_ = true;
        ShowMessage(L"The window closes when the recording is saved.");
        return;
    }
    enum { kStop = 101, kKeep, kStay };
    const TASKDIALOG_BUTTON buttons[] = {
        {kStop, L"&Stop and save the recording, then close"},
        {kKeep, L"&Close this window and keep recording\nOpen AppRecorder again to stop the recording"},
        {kStay, L"&Go back"}};
    TASKDIALOGCONFIG dialog{sizeof(dialog)};
    dialog.hwndParent = window_;
    dialog.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    dialog.pszWindowTitle = L"AppRecorder";
    dialog.pszMainInstruction = L"A recording is running";
    dialog.cButtons = (UINT)std::size(buttons);
    dialog.pButtons = buttons;
    dialog.nDefaultButton = kStay;
    int answer = options_.dialogs ? kStay : kStop;
    if (options_.dialogs) TaskDialogIndirect(&dialog, &answer, nullptr, nullptr);
    if (answer == kKeep) {
        DestroyWindow(window_);
    } else if (answer == kStop) {
        closeWhenSaved_ = true;
        Stop();
        if (phase_ == Phase::Idle) DestroyWindow(window_);  // it ended while the question was open
    }
}

// ------------------------------------------------------------------ folders and files
void MainWindow::BrowseFolder() {
    winrt::com_ptr<IFileOpenDialog> dialog;
    winrt::com_ptr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put())))) return;
    FILEOPENDIALOGOPTIONS flags = 0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dialog->SetTitle(L"Folder for recordings");
    if (SUCCEEDED(SHCreateItemFromParsingName(view_.Text(IDC_FOLDER).c_str(), nullptr, IID_PPV_ARGS(item.put())))) dialog->SetFolder(item.get());
    item = nullptr;
    PWSTR path = nullptr;
    if (FAILED(dialog->Show(window_)) || FAILED(dialog->GetResult(item.put())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
    view_.SetText(IDC_FOLDER, path);
    CoTaskMemFree(path);
    UpdateFreeSpace();
}

void MainWindow::OpenFolder() {
    std::wstring folder = FullPath(ReadControls()[L"out_dir"]);
    if (PathExists(lastOutput_) && (phase_ != Phase::Idle || Lower(lastOutput_).starts_with(Lower(folder)))) {
        ShellExecuteW(window_, L"open", L"explorer.exe", (L"/select,\"" + lastOutput_ + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    CreateFolders(folder);
    if (PathExists(folder)) ShellExecuteW(window_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else ShowMessage(L"Cannot open the folder: " + folder, true);
}

void MainWindow::PlayLast() {
    if (PathExists(lastOutput_)) ShellExecuteW(window_, L"open", lastOutput_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    else ShowMessage(L"The file no longer exists: " + lastOutput_, true);
}
