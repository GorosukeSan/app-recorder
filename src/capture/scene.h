// Scene: follows the windows of the target application, captures each one and draws them into one fixed-size canvas.
#pragma once
#include "capture/image.h"
#include "capture/window_capture.h"
#include "core/json.h"
#include "core/options.h"
#include "core/window_list.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

enum class SceneMode {
    Window,      // only the chosen window
    Foreground,  // the main window and the app's popups (menus, dropdowns, tooltips)
    Composite,   // every visible window of the app's process tree
};
enum class SceneLayout {
    Fixed,  // 1:1 by screen position
    Fit,    // scaled to the canvas, with bars
};
const char* SceneModeName(SceneMode mode);

struct SceneOptions {
    SceneMode mode = SceneMode::Window;
    SceneLayout layout = SceneLayout::Fit;
    HWND main = nullptr;
    DWORD pid = 0;                    // root of the target's process tree
    std::vector<DWORD> extraPids;     // more process trees drawn in composite mode
    bool followFront = false;         // foreground mode: switch to the app's frontmost main window
    bool clientOnly = false;          // reference rectangle = client area of the main window
    std::optional<RECT> crop;         // reference rectangle in main-window pixels
    SIZE canvas{};                    // 0 = from the windows
    SIZE maxCanvas{3840, 2160};       // limit of an automatic canvas, margin included
    int margin = 0;                   // extra room around an automatic, fixed canvas
    uint32_t background = 0;          // 0xRRGGBB
    CaptureOptions capture;
};
// Windows sends no picture of a minimized window; composite mode shows the other windows until it is restored.
bool CheckNotMinimized(const WindowInfo& target, SceneMode mode, std::string& error);
std::optional<SceneOptions> ReadSceneOptions(const Options& options, const WindowInfo& target, std::string& error);

class Scene {
public:
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
    ~Scene() { Stop(); }

    bool Start(const SceneOptions& options, std::string& error);
    void Stop();
    bool Update();              // follows the windows and pulls new frames; true when the picture changed
    void Render(Image& canvas) const;

    SIZE Size() const { return size_; }
    bool Ended() const { return ended_; }       // the chosen window was closed or stays hidden
    bool HasMainFrame() const;
    bool AllFramesReady() const;
    size_t WindowCount() const { return layers_.size(); }
    uint64_t Frames() const { return frames_; }
    bool BorderDisabled() const { return borderDisabled_; }
    std::string WindowsJson() const;

private:
    struct WantedWindow { HWND hwnd; RECT rect; bool popup; };
    struct Layer {
        HWND hwnd = nullptr;
        RECT rect{};
        bool popup = false;
        std::shared_ptr<WindowCapture> capture;
        Image image;
        uint64_t frame = 0;
    };
    std::vector<WantedWindow> FindAppWindows();
    std::vector<WantedWindow> FindWantedWindows();
    void FollowWindows();
    bool IsMain(const Layer& layer) const { return layer.hwnd == options_.main; }
    RECT LayersBounds() const;
    RECT ReferenceRect() const;
    void ChooseCanvas(RECT reference);
    bool IsMainClosed();

    SceneOptions options_;
    std::shared_ptr<CaptureDevice> device_;
    std::vector<Layer> layers_;      // bottom to top
    std::vector<HWND> refused_;      // windows that cannot be captured; not tried again
    std::vector<DWORD> pids_;
    RECT startBounds_{}, lastMainRect_{};
    SIZE size_{};
    double scale_ = 1;
    int inset_ = 0;
    ULONGLONG lastFollow_ = 0, lastPids_ = 0, hiddenSince_ = 0;
    uint64_t frames_ = 0;
    bool changed_ = true, ended_ = false, borderDisabled_ = false;
};
