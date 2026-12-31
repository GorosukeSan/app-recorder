// Behavior of the main window: what the controls do, the settings, the window list and the recording it watches.
#pragma once
#include "core/options.h"
#include "gui/gui_settings.h"
#include "gui/preview_worker.h"
#include "gui/view.h"
#include "session/launcher.h"

#include <memory>
#include <optional>

struct GuiOptions {
    TargetQuery target;          // window to choose at the start
    std::wstring filter;
    bool dialogs = true;         // false: problems are shown only in the status bar
};

class MainWindow {
public:
    explicit MainWindow(const GuiOptions& options) : options_(options) {}
    bool Create();
    int Run();

private:
    enum class Phase { Idle, Starting, Recording, Saving };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT OnMessage(UINT message, WPARAM wParam, LPARAM lParam);
    void OnCommand(int id, int notification);
    void OnTimer(UINT_PTR timer);
    void OnEndSession();

    void PlaceAtStart();
    void ShowMessage(const std::wstring& text, bool problem = false) { view_.SetMessage(text, problem); }
    void Alert(const std::wstring& text);
    void MoveFocus(int id);

    Settings ReadControls() const;
    void ShowSettings(const Settings& settings);
    void Edited();
    void Save();
    void ReloadIfChanged();
    void UpdateFreeSpace();

    void RefreshList(bool sort);
    void ApplyFilter();
    void Choose(HWND window);
    void UpdatePreview();
    void OnPicture(PreviewPicture picture);

    void SetPhase(Phase phase);
    bool Locked() const { return phase_ != Phase::Idle && !external_; }  // an own recording keeps its options
    void Start();
    void OnStarted(const LaunchResult& result);
    void Stop();
    void WatchRecording();
    void LookForOtherRecordings();
    void ShowProgress(const Session& session);
    void OnFinished(const Session& session);
    void Close();

    void EditAdvanced();
    void BrowseFolder();
    void OpenFolder();
    void PlayLast();

    GuiOptions options_;
    HWND window_ = nullptr;
    HWND focus_ = nullptr;             // control that gets the focus back when the window is activated
    View view_;
    LayoutSize size_ = kDefaultSize;
    std::unique_ptr<PreviewWorker> preview_;
    std::wstring previewKey_;
    SIZE previewSize_{};

    std::vector<WindowInfo> windows_;  // all; the list shows those that match the filter

    Settings advanced_;                // values without a control on the main window
    Settings shown_;                   // values as they were last read from or written to the file
    bool filling_ = false;             // the controls change because of the program, not the user
    bool dirty_ = false;

    Phase phase_ = Phase::Idle;
    std::wstring session_, lastOutput_;
    bool external_ = false;            // the shown recording was started by the CLI, the MCP server or an earlier GUI
    bool closeWhenSaved_ = false;
};
