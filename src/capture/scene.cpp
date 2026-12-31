#include "capture/scene.h"

#include "core/process.h"
#include "core/text.h"
#include "core/values.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr ULONGLONG kFollowIntervalMs = 50, kProcessIntervalMs = 1000, kFirstFrameTimeoutMs = 2000;
constexpr ULONGLONG kHiddenMs = 2000;  // some applications hide their window for a moment, for example to go full screen
// Canvases this close to the window's size are treated as equal: the canvas is rounded up for the encoder.
constexpr int kAlignmentSlack = 16;

bool HasClass(HWND window, std::initializer_list<const wchar_t*> names) {
    wchar_t name[128] = L"";
    GetClassNameW(window, name, (int)std::size(name));
    return std::any_of(names.begin(), names.end(), [&](const wchar_t* n) { return _wcsicmp(n, name) == 0; });
}

bool IsPopup(HWND window) {
    if (HasClass(window, {L"#32768", L"tooltips_class32", L"ComboLBox", L"DropDown", L"Net UI Tool Window", L"SysDragImage"})) return true;
    LONG style = GetWindowLongW(window, GWL_STYLE), extended = GetWindowLongW(window, GWL_EXSTYLE);
    if (extended & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return true;
    return (style & WS_POPUP) && (style & WS_CAPTION) != WS_CAPTION && !(style & WS_THICKFRAME) && GetWindow(window, GW_OWNER);
}

bool IsNeverDrawn(HWND window) {
    if (HasClass(window, {L"SysShadow", L"IME", L"MSCTFIME UI", L"ForegroundStaging", L"Windows.UI.Core.CoreWindow",
                          L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"})) return true;
    BYTE alpha = 255;
    DWORD flags = 0;
    if ((GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_LAYERED) && GetLayeredWindowAttributes(window, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) && alpha == 0)
        return true;
    return IsCloaked(window);
}

int Width(const RECT& r) { return r.right - r.left; }
int Height(const RECT& r) { return r.bottom - r.top; }

// The part of the main window (in window pixels) that the canvas shows.
RECT CropOf(HWND window, const SceneOptions& options, const Image& image) {
    RECT rect{0, 0, image.width, image.height};
    if (options.crop) {
        rect = *options.crop;
    } else if (options.clientOnly) {
        RECT frame = VisibleFrame(window), client{};
        GetClientRect(window, &client);
        MapWindowPoints(window, nullptr, (POINT*)&client, 2);
        rect = client;
        OffsetRect(&rect, -frame.left, -frame.top);
    }
    rect.left = std::clamp<LONG>(rect.left, 0, image.width);
    rect.top = std::clamp<LONG>(rect.top, 0, image.height);
    rect.right = std::clamp<LONG>(rect.right, rect.left, image.width);
    rect.bottom = std::clamp<LONG>(rect.bottom, rect.top, image.height);
    return rect;
}

// Popups drawn with GDI may carry alpha 0 everywhere, which would make them invisible.
void RepairAlpha(Image& image) {
    auto& p = image.pixels;
    for (size_t i = 3; i < p.size(); i += 4)
        if (p[i]) return;
    for (size_t i = 3; i < p.size(); i += 4) p[i] = 255;
}
}  // namespace

const char* SceneModeName(SceneMode mode) {
    return mode == SceneMode::Foreground ? "foreground" : mode == SceneMode::Composite ? "composite" : "window";
}

bool CheckNotMinimized(const WindowInfo& target, SceneMode mode, std::string& error) {
    if (!target.minimized || mode == SceneMode::Composite) return true;
    error = "the window is minimized; restore it first (Windows sends no picture of minimized windows)";
    return false;
}

std::optional<SceneOptions> ReadSceneOptions(const Options& options, const WindowInfo& target, std::string& error) {
    SceneOptions scene;
    std::wstring mode = options.Text(L"mode", L"window");
    scene.mode = mode == L"foreground" ? SceneMode::Foreground : mode == L"composite" ? SceneMode::Composite : SceneMode::Window;
    scene.layout = scene.mode == SceneMode::Window ? SceneLayout::Fit : SceneLayout::Fixed;
    if (std::wstring layout = options.Text(L"layout"); !layout.empty()) scene.layout = layout == L"fit" ? SceneLayout::Fit : SceneLayout::Fixed;
    scene.main = target.hwnd;
    scene.pid = target.pid;
    if (options.Has(L"also-pid")) {
        ReadIds(options.Text(L"also-pid"), scene.extraPids);
        for (DWORD pid : scene.extraPids)
            if (!ProcessStartTime(pid)) {
                error = "--also-pid: no running process " + std::to_string(pid);
                return std::nullopt;
            }
    }
    scene.followFront = options.IsOn(L"follow-front");
    scene.clientOnly = options.IsOn(L"client");
    if (RECT crop{}; ReadRect(options.Text(L"crop"), crop)) scene.crop = crop;
    ReadSize(options.Text(L"canvas"), scene.canvas);
    ReadColor(options.Text(L"background"), scene.background);
    scene.margin = options.Integer(L"margin", 0);
    scene.maxCanvas = {options.Integer(L"max-width", 3840), options.Integer(L"max-height", 2160)};
    scene.capture.cursor = options.IsOn(L"cursor");
    scene.capture.secondaryWindows = options.IsOn(L"secondary-windows");
    return scene;
}

void Scene::Stop() {
    for (auto& layer : layers_) layer.capture->Stop();
    layers_.clear();
}

// Visible windows of the application, topmost first.
std::vector<Scene::WantedWindow> Scene::FindAppWindows() {
    std::vector<HWND> all;
    EnumWindows([](HWND window, LPARAM list) -> BOOL { reinterpret_cast<std::vector<HWND>*>(list)->push_back(window); return TRUE; }, (LPARAM)&all);
    std::vector<WantedWindow> found;
    for (HWND window : all) {
        if (!IsWindowVisible(window) || IsIconic(window)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        HWND owner = GetWindow(window, GW_OWNER);
        bool ownedByLayer = owner && std::any_of(layers_.begin(), layers_.end(), [&](auto& layer) { return layer.hwnd == owner; });
        if (!ownedByLayer && std::find(pids_.begin(), pids_.end(), pid) == pids_.end()) continue;
        if (IsNeverDrawn(window)) continue;
        RECT rect = VisibleFrame(window);
        if (Width(rect) >= 2 && Height(rect) >= 2) found.push_back({window, rect, IsPopup(window)});
    }
    return found;
}

// The windows that belong into the picture now, bottom to top.
std::vector<Scene::WantedWindow> Scene::FindWantedWindows() {
    std::vector<WantedWindow> app;
    if (options_.mode != SceneMode::Window) app = FindAppWindows();
    if (options_.mode == SceneMode::Composite) return {app.rbegin(), app.rend()};

    if (options_.mode == SceneMode::Foreground && options_.followFront) {
        auto front = std::find_if(app.begin(), app.end(), [](auto& w) { return !w.popup; });
        if (front != app.end()) options_.main = front->hwnd;
    }
    std::vector<WantedWindow> wanted;
    if (IsWindow(options_.main)) {
        // A minimized window reports a rectangle far off screen; its last place and picture are kept instead.
        if (!IsIconic(options_.main)) lastMainRect_ = VisibleFrame(options_.main);
        wanted.push_back({options_.main, lastMainRect_, false});
    }
    for (auto window = app.rbegin(); window != app.rend(); ++window)
        if (window->popup && window->hwnd != options_.main) wanted.push_back(*window);
    return wanted;
}

void Scene::FollowWindows() {
    lastFollow_ = GetTickCount64();
    if (lastFollow_ - lastPids_ >= kProcessIntervalMs) {
        std::vector<DWORD> roots = options_.extraPids;
        roots.insert(roots.begin(), options_.pid);
        pids_ = ProcessTree(roots);
        lastPids_ = lastFollow_;
    }

    std::vector<Layer> next;
    std::vector<HWND> before;
    for (auto& layer : layers_) before.push_back(layer.hwnd);
    for (auto& wanted : FindWantedWindows()) {
        auto known = std::find_if(layers_.begin(), layers_.end(), [&](auto& layer) { return layer.hwnd == wanted.hwnd; });
        Layer layer;
        if (known != layers_.end()) {
            layer = std::exchange(*known, {});
            if (!EqualRect(&layer.rect, &wanted.rect)) changed_ = true;
        } else {
            if (std::find(refused_.begin(), refused_.end(), wanted.hwnd) != refused_.end()) continue;
            layer.hwnd = wanted.hwnd;
            layer.capture = std::make_shared<WindowCapture>();
            std::string error;
            if (!layer.capture->Start(device_, wanted.hwnd, options_.capture, error)) {
                refused_.push_back(wanted.hwnd);
                continue;
            }
            borderDisabled_ = borderDisabled_ || layer.capture->BorderDisabled();
        }
        layer.rect = wanted.rect;
        layer.popup = wanted.popup;
        next.push_back(std::move(layer));
    }
    for (auto& gone : layers_)
        if (gone.capture) gone.capture->Stop();
    layers_ = std::move(next);
    if (!std::equal(layers_.begin(), layers_.end(), before.begin(), before.end(), [](auto& layer, HWND hwnd) { return layer.hwnd == hwnd; })) changed_ = true;
    std::erase_if(refused_, [](HWND window) { return !IsWindow(window); });

    ended_ = IsMainClosed();
}

bool Scene::IsMainClosed() {
    if (!IsWindow(options_.main)) return true;
    // Applications that live on in the notification area only hide their window when the user closes it.
    if (IsWindowVisible(options_.main)) hiddenSince_ = 0;
    else if (!hiddenSince_) hiddenSince_ = lastFollow_;
    return hiddenSince_ && lastFollow_ - hiddenSince_ >= kHiddenMs;
}

bool Scene::Update() {
    if (GetTickCount64() - lastFollow_ >= kFollowIntervalMs) FollowWindows();
    for (auto& layer : layers_) {
        if (layer.capture->FrameCount() == layer.frame || !layer.capture->Grab(layer.image, layer.frame)) continue;
        if (layer.popup) RepairAlpha(layer.image);
        ++frames_;
        changed_ = true;
    }
    return std::exchange(changed_, false);
}

bool Scene::HasMainFrame() const {
    return std::any_of(layers_.begin(), layers_.end(), [&](auto& layer) { return (options_.mode == SceneMode::Composite || IsMain(layer)) && !layer.image.Empty(); });
}

bool Scene::AllFramesReady() const {
    return !layers_.empty() && std::none_of(layers_.begin(), layers_.end(), [](auto& layer) { return layer.image.Empty(); });
}

RECT Scene::LayersBounds() const {
    RECT bounds = layers_.front().rect;
    for (auto& layer : layers_) UnionRect(&bounds, &bounds, &layer.rect);
    return bounds;
}

// The screen rectangle that maps onto the canvas.
RECT Scene::ReferenceRect() const {
    if (options_.mode == SceneMode::Composite) return options_.layout == SceneLayout::Fit && !layers_.empty() ? LayersBounds() : startBounds_;
    auto main = std::find_if(layers_.begin(), layers_.end(), [&](auto& layer) { return IsMain(layer); });
    if (main == layers_.end()) return lastMainRect_;
    if (main->image.Empty()) return main->rect;
    RECT rect = CropOf(main->hwnd, options_, main->image);
    OffsetRect(&rect, main->rect.left, main->rect.top);
    return rect;
}

bool Scene::Start(const SceneOptions& options, std::string& error) {
    options_ = options;
    device_ = std::make_shared<CaptureDevice>();
    if (!device_->Create(error)) return false;
    lastMainRect_ = VisibleFrame(options_.main);
    FollowWindows();
    if (layers_.empty()) {
        error = options_.mode == SceneMode::Composite ? "no capturable window of the target process" : "could not capture the target window";
        return false;
    }
    ULONGLONG deadline = GetTickCount64() + kFirstFrameTimeoutMs;
    while (GetTickCount64() < deadline) {
        Update();
        if (options_.mode == SceneMode::Composite ? AllFramesReady() : HasMainFrame()) break;
        Sleep(10);
    }
    if (!layers_.empty()) startBounds_ = LayersBounds();
    RECT reference = ReferenceRect();
    if (Width(reference) <= 0 || Height(reference) <= 0) {
        error = "the crop is outside the window";
        return false;
    }
    ChooseCanvas(reference);
    changed_ = true;
    return true;
}

void Scene::ChooseCanvas(RECT reference) {
    auto rounded = [](SIZE size) {  // other widths come out sheared from some H.264 encoders
        return SIZE{std::max(64L, (size.cx + 15) & ~15L), std::max(64L, (size.cy + 1) & ~1L)};
    };
    size_ = rounded(options_.canvas);
    if (options_.canvas.cx == 0) {
        inset_ = options_.layout == SceneLayout::Fixed ? options_.margin : 0;
        int width = std::max(16, Width(reference)), height = std::max(16, Height(reference));
        // The margin counts towards the limit: H.264 encoders refuse pictures wider than 4096.
        scale_ = std::min({1.0, std::max(64.0, options_.maxCanvas.cx - 2.0 * inset_) / width, std::max(64.0, options_.maxCanvas.cy - 2.0 * inset_) / height});
        auto scaled = [&] { return rounded({(LONG)(width * scale_) + 2 * inset_, (LONG)(height * scale_) + 2 * inset_}); };
        // Raised limits can allow a larger area than the encoder does.
        for (size_ = scaled(); !FitsEncoder(size_) && scale_ > 0.01; size_ = scaled()) scale_ *= 0.99;
    }
}

void Scene::Render(Image& canvas) const {
    canvas.Reset(size_.cx, size_.cy);
    canvas.Fill(options_.background);
    RECT reference = ReferenceRect();
    int width = std::max(1, Width(reference)), height = std::max(1, Height(reference));
    double scale = scale_, left = inset_, top = inset_;
    if (options_.layout == SceneLayout::Fit) {
        bool sameSize = std::abs(size_.cx - width) < kAlignmentSlack && std::abs(size_.cy - height) < kAlignmentSlack;
        scale = sameSize ? 1.0 : std::min((double)size_.cx / width, (double)size_.cy / height);
        left = std::floor((size_.cx - width * scale) / 2);
        top = std::floor((size_.cy - height * scale) / 2);
    }
    const RECT whole{0, 0, size_.cx, size_.cy};
    const RECT shown{(LONG)left, (LONG)top, (LONG)std::ceil(left + width * scale), (LONG)std::ceil(top + height * scale)};
    for (auto& layer : layers_) {
        if (layer.image.Empty()) continue;
        Placement at;
        at.x = left + (layer.rect.left - reference.left) * scale;
        at.y = top + (layer.rect.top - reference.top) * scale;
        at.scale = scale;
        // Outside composite mode the crop applies to the main window; popups may stick out of it.
        at.clip = IsMain(layer) && options_.mode != SceneMode::Composite ? shown : whole;
        // Main windows are drawn opaque: some applications leave garbage in the alpha channel.
        at.blend = layer.popup;
        DrawImage(canvas, layer.image, at);
    }
}

std::string Scene::WindowsJson() const {
    JsonArray windows;
    for (auto& layer : layers_) {
        wchar_t name[128];
        std::wstring className(name, GetClassNameW(layer.hwnd, name, (int)std::size(name)));
        JsonArray rect;
        for (LONG value : {layer.rect.left, layer.rect.top, layer.rect.right - layer.rect.left, layer.rect.bottom - layer.rect.top}) rect.Raw(std::to_string(value));
        windows.Raw(JsonObject().Text("hwnd", HandleText(layer.hwnd)).Text("class", className).Bool("popup", layer.popup).Bool("main", IsMain(layer)).Raw("rect", rect.Str()).Str());
    }
    return windows.Str();
}
