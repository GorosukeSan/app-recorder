#include "session/record_options.h"

#include "core/files.h"
#include "core/text.h"
#include "core/values.h"

#include <algorithm>

namespace {
template <int Low, int High> bool IntegerWithin(const std::wstring& text) {
    int64_t value = 0;
    return ReadInteger(text, value) && value >= Low && value <= High;
}
bool PositiveNumber(const std::wstring& text) {
    double value = 0;
    return ReadNumber(text, value) && value > 0;
}
bool NotNegative(const std::wstring& text) {
    double value = 0;
    return ReadNumber(text, value) && value >= 0;
}
bool IsHandle(const std::wstring& text) {
    if (text.empty()) return false;
    wchar_t* end = nullptr;
    return std::wcstoull(text.c_str(), &end, 0) != 0 && *end == L'\0';
}
template <class T, bool (*Read)(const std::wstring&, T&)> bool Readable(const std::wstring& text) {
    T value{};
    return Read(text, value);
}
bool IsSheet(const std::wstring& text) {
    std::vector<SheetSpec> specs;
    std::string error;
    return ReadSheetSpecs(text, specs, error) && !specs.empty();
}

constexpr ValueRule kMode{[](const std::wstring& t) { return t == L"window" || t == L"foreground" || t == L"composite"; }, "window, foreground or composite"};
constexpr ValueRule kLayout{[](const std::wstring& t) { return t == L"fixed" || t == L"fit"; }, "fixed or fit"};
constexpr ValueRule kCanvas{[](const std::wstring& t) { return t == L"auto" || Readable<SIZE, ReadSize>(t); }, "auto or WIDTHxHEIGHT, 16 to 4096 each and no larger than 4096x2304 in area"};
constexpr ValueRule kColor{Readable<uint32_t, ReadColor>, "#RRGGBB, r,g,b or black, white, gray, red, green, blue, magenta"};
constexpr ValueRule kCrop{Readable<RECT, ReadRect>, "x,y,width,height in pixels"};
constexpr ValueRule kMargin{IntegerWithin<0, 2000>, "a whole number from 0 to 2000"};
constexpr ValueRule kFps{IntegerWithin<1, 120>, "a whole number from 1 to 120"};
constexpr ValueRule kSide{IntegerWithin<64, kMaxCanvasSide>, "a whole number from 64 to 4096"};
constexpr ValueRule kProcessIds{Readable<std::vector<DWORD>, ReadIds>, "process ids separated by commas"};
constexpr ValueRule kHandle{IsHandle, "a window handle such as 0x1A2B3C"};
constexpr ValueRule kSheet{IsSheet, "a contact sheet such as 2-3:every=5:cols=5 or all:count=20"};

using enum OptionKind;
constexpr OptionSpec kTargetTable[] = {
    {L"hwnd", Value, &kHandle, "HANDLE", "window handle from list; the other target options are then ignored"},
    {L"pid", Value, &kProcessId, "ID", "process id"},
    {L"process", Value, nullptr, "NAME", "executable name, with or without .exe"},
    {L"title", Value, nullptr, "TEXT", "part of the window title, upper and lower case are the same"},
};

constexpr OptionSpec kSceneTable[] = {
    {L"mode", Value, &kMode, "MODE", "window = only the chosen window (default); foreground = also the app's menus and pop-ups; composite = every window of the app"},
    {L"canvas", Value, &kCanvas, "auto|WxH", "picture size, at most 4096 per side and 4096x2304 in area, rounded up to a width divisible by 16 and an even height (default auto: the window, or all windows in composite mode)"},
    {L"layout", Value, &kLayout, "fixed|fit", "fixed = 1:1 by screen position (default for foreground and composite); fit = scaled to the canvas (default for window)"},
    {L"margin", Value, &kMargin, "PIXELS", "room around an automatic canvas for menus that stick out (fixed layout)"},
    {L"background", Value, &kColor, "COLOR", "color where no window is (default black)"},
    {L"follow-front", Toggle, nullptr, "", "foreground mode: follow the app's frontmost main window"},
    {L"client", Toggle, nullptr, "", "show only the client area of the main window"},
    {L"crop", Value, &kCrop, "X,Y,W,H", "show only this part of the main window"},
    {L"cursor", Toggle, nullptr, "", "include the mouse cursor (default off)"},
    {L"also-pid", Value, &kProcessIds, "ID[,ID]", "more applications: their windows join a composite picture, their sound is mixed in"},
    {L"max-width", Value, &kSide, "PIXELS", "limit of an automatic canvas (default 3840)"},
    {L"max-height", Value, &kSide, "PIXELS", "limit of an automatic canvas (default 2160)"},
    {L"secondary-windows", Toggle, nullptr, "", "let Windows add the window's own pop-ups (Windows 11 24H2 and later)"},
};

constexpr OptionSpec kRecordTable[] = {
    {L"out", Value, nullptr, "FILE.mp4", "output file; an existing file is replaced"},
    {L"out-dir", Value, nullptr, "FOLDER", "folder for an automatic name (default Videos\\AppRecorder)"},
    {L"fps", Value, &kFps, "N", "frames per second (default 30)"},
    {L"max-seconds", Value, &kNotNegative, "N", "stop after this time; 0 = no limit (default)"},
    {L"bitrate", Value, &kPositiveNumber, "MBPS", "video bitrate (default: from size and frame rate)"},
    {L"audio", Toggle, nullptr, "", "record the app's sound (default on)"},
    {L"audio-pid", Value, &kProcessId, "ID", "record the sound of this process and its children instead"},
    {L"hw", Toggle, nullptr, "", "use the hardware encoder when there is one (default on)"},
    {L"compressed", Toggle, nullptr, "", "after the recording also write <name>.small.mp4, or <name>.small-2.mp4 when that exists"},
    {L"compressed-max-mb", Value, &kPositiveNumber, "MB", "size target of the small copy (default 25)"},
    {L"compressed-height", Value, &kSide, "PIXELS", "greatest height of the small copy (default 1080)"},
    {L"sheet", Optional, &kSheet, "SPEC", "after the recording also write <name>.sheet.png, or a free name when that exists; several specs are separated by ;"},
    {L"sheet-spec", Value, &kSheet, "SPEC", "what --sheet without a spec means (default all:count=20:cols=5)"},
    {L"sheet-from", Value, &kNotNegative, "SECONDS", "one more contact sheet, described by single options: start"},
    {L"sheet-to", Value, &kNotNegative, "SECONDS", "end of the range"},
    {L"sheet-every", Value, &kPositiveInteger, "N", "every Nth frame"},
    {L"sheet-step", Value, &kPositiveNumber, "SECONDS", "one frame per step", L"sheet-step-seconds"},
    {L"sheet-count", Value, &kPositiveInteger, "N", "N frames spread over the range"},
    {L"sheet-columns", Value, &kPositiveInteger, "N", "frames per row", L"sheet-cols"},
    {L"sheet-rows", Value, nullptr, "auto|N", "fixed number of rows"},
    {L"sheet-thumb-width", Value, &kPositiveInteger, "PIXELS", "width of one frame"},
    {L"sheet-no-labels", Toggle, nullptr, "", "leave out the time labels"},
};

constexpr OptionSpec kSharedTable[] = {
    {L"settings", Toggle, nullptr, "", "use settings.json for options that are not given (default on)"},
};

struct SheetOption { const wchar_t *option, *key; };
constexpr SheetOption kSheetOptions[] = {
    {L"sheet-from", L"from"}, {L"sheet-to", L"to"}, {L"sheet-every", L"every"}, {L"sheet-step", L"step"},
    {L"sheet-count", L"count"}, {L"sheet-columns", L"cols"}, {L"sheet-rows", L"rows"}, {L"sheet-thumb-width", L"width"},
};

bool HasSingleSheetOptions(const Options& options) {
    return options.IsOn(L"sheet-no-labels") || std::any_of(std::begin(kSheetOptions), std::end(kSheetOptions), [&](auto& o) { return options.Has(o.option); });
}

bool ReadSheets(const Options& options, std::vector<SheetSpec>& sheets, std::string& error) {
    std::wstring sheet = options.Text(L"sheet", L"");
    if (sheet == L"false") return true;
    if (sheet == L"true") sheet = options.Text(L"sheet-spec", kDefaultSheetSpec);
    if (!ReadSheetSpecs(sheet, sheets, error)) return false;
    if (!HasSingleSheetOptions(options)) return true;
    SheetSpec spec;
    for (auto& [option, key] : kSheetOptions)
        if (options.Has(option) && !SetSheetValue(spec, key, options.Text(option), error)) return false;
    spec.labels = !options.IsOn(L"sheet-no-labels");
    sheets.push_back(spec);
    return CheckSheetRange(spec, error);
}

std::wstring AutomaticOutput(const Options& options, const WindowInfo& target) {
    std::wstring folder = options.Text(L"out-dir");
    if (folder.empty()) folder = DefaultOutputFolder(MediaFolder::Videos);
    std::wstring stem = folder + L"\\" + target.AppName() + L"_" + Timestamp(), path = stem + L".mp4";
    // Two recordings of one application can start within the same second.
    for (int i = 2; PathExists(path) || HasPartial(path, L".mp4"); ++i) path = stem + L"-" + std::to_wstring(i) + L".mp4";
    return path;
}
}  // namespace

constexpr ValueRule kPositiveInteger{IntegerWithin<1, 1'000'000>, "a whole number from 1"};
constexpr ValueRule kPositiveNumber{PositiveNumber, "a number above 0"};
constexpr ValueRule kNotNegative{NotNegative, "a number from 0"};
// Anything else could be a recording that a picture would replace.
constexpr ValueRule kPngFile{[](const std::wstring& t) { return Lower(t).ends_with(L".png"); }, "a file name that ends with .png"};
constexpr ValueRule kProcessId{IntegerWithin<1, 0x7FFFFFFF>, "a process id"};

const OptionTable kTargetOptions = kTargetTable, kSceneOptions = kSceneTable, kRecordOptions = kRecordTable, kSharedOptions = kSharedTable;

TargetQuery ReadTargetQuery(const Options& options) {
    return {options.Text(L"hwnd"), options.Text(L"process"), options.Text(L"title"), (DWORD)options.Number(L"pid", 0)};
}

const std::vector<std::wstring> kSettingKeys = {
    L"mode", L"canvas", L"layout", L"margin", L"background", L"follow_front", L"cursor", L"audio", L"fps", L"max_seconds", L"out_dir",
    L"compressed", L"compressed_max_mb", L"compressed_height", L"sheet", L"sheet_spec"};

const OptionSpec* SettingOption(const std::wstring& key) {
    if (std::find(kSettingKeys.begin(), kSettingKeys.end(), key) == kSettingKeys.end()) return nullptr;
    std::wstring name = key;
    std::replace(name.begin(), name.end(), L'_', L'-');
    const OptionTable tables[] = {kSceneOptions, kRecordOptions};
    return FindOption(tables, name);
}

bool ApplySettings(std::span<const OptionTable> tables, Options& options, std::string& error) {
    if (!options.IsOn(L"settings", true)) return true;
    Settings settings = LoadSettings();
    for (auto& key : kSettingKeys) {
        const OptionSpec* option = SettingOption(key);
        auto value = settings.find(key);
        if (value == settings.end() || value->second.empty() || options.Has(option->name) || !FindOption(tables, option->name)) continue;
        if (key == L"sheet" && HasSingleSheetOptions(options)) continue;
        if (!CheckValue(*option, value->second, error)) {
            error = "settings.json, " + error;
            return false;
        }
        options.Set(option->name, value->second);
    }
    return true;
}

std::optional<RecordConfig> ReadRecordConfig(const Options& options, const WindowInfo& target, std::string& error) {
    auto scene = ReadSceneOptions(options, target, error);
    if (!scene || !CheckNotMinimized(target, scene->mode, error)) return std::nullopt;
    RecordConfig config;
    config.target = target;
    config.scene = *scene;
    config.fps = options.Integer(L"fps", 30);
    config.maxSeconds = options.Number(L"max-seconds", 0);
    config.bitrate = options.Number(L"bitrate", 0) * 1e6;
    config.audio = options.IsOn(L"audio", true);
    config.hardware = options.IsOn(L"hw", true);
    config.audioPid = (DWORD)options.Number(L"audio-pid", target.pid);
    if (options.IsOn(L"compressed")) config.compress = CompressOptions{options.Number(L"compressed-max-mb", 25), options.Integer(L"compressed-height", 1080), {}};
    if (!ReadSheets(options, config.sheets, error)) return std::nullopt;
    config.output = options.Text(L"out");
    if (config.output.empty()) config.output = AutomaticOutput(options, target);
    config.output = FullPath(config.output);
    if (!Lower(config.output).ends_with(L".mp4")) {
        error = "--out: the file name must end with .mp4";
        return std::nullopt;
    }
    return config;
}
