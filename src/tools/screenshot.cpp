#include "tools/screenshot.h"

#include "core/files.h"
#include "core/text.h"

namespace {
constexpr ULONGLONG kTimeoutMs = 1500;
constexpr ULONGLONG kSettleMs = 120;  // the first frame of a popup can still be empty
}  // namespace

bool TakeScreenshot(const WindowInfo& target, const SceneOptions& options, const std::wstring& output, const PreviewFile& preview, JsonObject& result, std::string& error) {
    if (!CheckNotMinimized(target, options.mode, error)) return false;
    std::wstring path = FullPath(!output.empty() ? output : DefaultOutputFolder(MediaFolder::Pictures) + L"\\" + target.AppName() + L"_" + Timestamp() + L".png");
    if (!preview.path.empty() && SameFile(path, preview.path)) {
        error = "the screenshot and the preview must be different files";
        return false;
    }
    Scene scene;
    if (!scene.Start(options, error)) return false;
    ULONGLONG deadline = GetTickCount64() + kTimeoutMs, readySince = 0;
    while (GetTickCount64() < deadline) {
        scene.Update();
        if (!scene.AllFramesReady()) readySince = 0;
        else if (!readySince) readySince = GetTickCount64();
        else if (GetTickCount64() - readySince > kSettleMs) break;
        Sleep(15);
    }
    if (!scene.HasMainFrame()) {
        error = "no picture received from the window";
        return false;
    }
    Image image;
    scene.Render(image);
    std::string windows = scene.WindowsJson();
    scene.Stop();
    if (!(output.empty() ? SaveNewPng(path, image) : SavePng(path, image))) {
        error = "cannot write " + Utf8(path);
        return false;
    }
    result.Text("path", path);
    if (!preview.path.empty()) {
        std::wstring copy = FullPath(preview.path);
        if (SavePng(copy, FitInside(image, preview.maxSide, preview.maxSide))) result.Text("preview", copy);
    }
    result.Int("width", image.width).Int("height", image.height).Text("mode", SceneModeName(options.mode)).Raw("windows", windows).Raw("window", WindowJson(target).Str());
    return true;
}
