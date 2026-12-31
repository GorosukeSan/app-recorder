#include "cli/commands.h"

#include "core/files.h"
#include "core/text.h"
#include "core/values.h"
#include "encode/compress.h"
#include "session/launcher.h"
#include "session/recorder.h"
#include "session/record_options.h"
#include "session/session_store.h"
#include "tools/analyze.h"
#include "tools/contact_sheet.h"
#include "tools/screenshot.h"
#include "tools/test_window.h"

#include <cstdio>

using enum OptionKind;

void PrintLine(const std::string& text) {
    std::string line = text + "\n";
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fflush(stdout);
}

namespace {
// ------------------------------------------------------------------ option tables
constexpr OptionSpec kListTable[] = {{L"filter", Value, nullptr, "TEXT", "only windows whose title or process name contains this"}};
constexpr OptionSpec kSessionTable[] = {{L"session", Value, nullptr, "ID", "session id from start"}};
constexpr OptionSpec kStopTable[] = {{L"timeout", Value, &kNotNegative, "SECONDS", "how long to wait for the files (default 900)"}};
constexpr OptionSpec kStatusTable[] = {
    {L"active", Toggle, nullptr, "", "only recordings that are still running"},
    {L"limit", Value, &kPositiveInteger, "N", "newest N sessions (default 10)"},
};
constexpr OptionSpec kFileTable[] = {{L"file", Value, nullptr, "FILE.mp4", "same as the positional argument"}};
constexpr OptionSpec kPreviewTable[] = {
    {L"preview", Value, &kPngFile, "FILE.png", "also write a downscaled copy"},
    {L"preview-max", Value, &kPositiveInteger, "PIXELS", "longest side of that copy (default 1280)"},
};
constexpr OptionSpec kScreenshotTable[] = {{L"out", Value, &kPngFile, "FILE.png", "output file (default Pictures\\AppRecorder)"}};
constexpr OptionSpec kCompressTable[] = {
    {L"out", Value, nullptr, "FILE.mp4", "output file, replaced when it exists (default <name>.small.mp4 or, when that exists, <name>.small-2.mp4)"},
    {L"max-mb", Value, &kPositiveNumber, "MB", "size target (default 25)"},
    {L"height", Value, &kPositiveInteger, "PIXELS", "greatest height (default 1080)"},
};
constexpr OptionSpec kSheetTable[] = {
    {L"out", Value, &kPngFile, "FILE.png", "output file, replaced when it exists (default <name>.sheet.png or, when that exists, <name>.sheet-2.png)"},
    {L"spec", Value, nullptr, "SPEC", "everything in one text, for example 2-3:every=5:cols=5; the options below override it"},
    {L"from", Value, nullptr, "SECONDS", "start of the range (default 0)"},
    {L"to", Value, nullptr, "SECONDS", "end of the range, inclusive (default the end of the video)"},
    {L"every", Value, nullptr, "N", "every Nth frame"},
    {L"step-seconds", Value, nullptr, "SECONDS", "one frame per step", L"step"},
    {L"count", Value, nullptr, "N", "N frames spread over the range (default 20)"},
    {L"columns", Value, nullptr, "N", "frames per row (default 5)", L"cols"},
    {L"rows", Value, nullptr, "auto|N", "fixed number of rows; frames that do not fit are left out"},
    {L"thumb-width", Value, nullptr, "PIXELS", "width of one frame (default up to 480)"},
    {L"gap", Value, nullptr, "PIXELS", "space between frames (default 4)"},
    {L"background", Value, nullptr, "COLOR", "color of the gaps (default #202020)"},
    {L"max-frames", Value, nullptr, "N", "limit with automatic rows (default 400)"},
    {L"labels", Toggle, nullptr, "", "write the time on each frame (default on)"},
};
constexpr OptionSpec kAnalyzeTable[] = {
    {L"window", Value, &kPositiveNumber, "SECONDS", "length of one sound level window (default 0.5)"},
    {L"freqs", Value, nullptr, "HZ[,HZ]", "also measure these tones"},
    {L"audio", Toggle, nullptr, "", "measure the sound (default on)"},
    {L"frame-at", Value, &kNotNegative, "SECONDS", "decode the frame at this time and give its mean color"},
    {L"frame-png", Value, &kPngFile, "FILE.png", "save that frame"},
};
constexpr OptionSpec kSettingsTable[] = {
    {L"mode", Value, nullptr, "MODE", ""}, {L"canvas", Value, nullptr, "auto|WxH", ""}, {L"layout", Value, nullptr, "fixed|fit", ""},
    {L"margin", Value, nullptr, "PIXELS", ""}, {L"background", Value, nullptr, "COLOR", ""}, {L"follow-front", Value, nullptr, "true|false", ""},
    {L"cursor", Value, nullptr, "true|false", ""}, {L"audio", Value, nullptr, "true|false", ""}, {L"fps", Value, nullptr, "N", ""},
    {L"max-seconds", Value, nullptr, "N", ""}, {L"out-dir", Value, nullptr, "FOLDER", ""}, {L"compressed", Value, nullptr, "true|false", ""},
    {L"compressed-max-mb", Value, nullptr, "MB", ""}, {L"compressed-height", Value, nullptr, "PIXELS", ""}, {L"sheet", Value, nullptr, "true|false", ""},
    {L"sheet-spec", Value, nullptr, "SPEC", "default of the option with the same name; the value \"default\" removes it"},
};
constexpr OptionSpec kTestWindowTable[] = {
    {L"title", Value, nullptr, "TEXT", ""}, {L"color", Value, nullptr, "R,G,B", ""}, {L"tone", Value, &kPositiveNumber, "HZ", ""},
    {L"amp", Value, &kPositiveNumber, "0-1", ""}, {L"pattern", Value, nullptr, "onoff|continuous", ""}, {L"seconds", Value, &kPositiveNumber, "N", "close after this time"},
    {L"x", Value, nullptr, "N", ""}, {L"y", Value, nullptr, "N", ""}, {L"width", Value, nullptr, "N", ""}, {L"height", Value, nullptr, "N", ""},
    {L"topmost", Toggle, nullptr, "", ""}, {L"activate", Toggle, nullptr, "", ""}, {L"second-window", Toggle, nullptr, "", ""},
    {L"resize-at", Value, &kPositiveNumber, "SECONDS", ""}, {L"minimize-at", Value, &kPositiveNumber, "SECONDS", ""},
    {L"hide-at", Value, &kPositiveNumber, "SECONDS", ""}, {L"minimized", Toggle, nullptr, "", ""},
    {L"popup-at", Value, &kPositiveNumber, "SECONDS", ""}, {L"menu-at", Value, &kPositiveNumber, "SECONDS", ""},
};

// ------------------------------------------------------------------ helpers
bool ReadFileArgument(const Options& options, std::wstring& file, std::string& error) {
    file = options.Text(L"file", options.positional.empty() ? L"" : options.positional[0]);
    if (file.empty()) error = "name the video file";
    return !file.empty();
}

PreviewFile ReadPreview(const Options& options) { return {options.Text(L"preview"), options.Integer(L"preview-max", 1280)}; }

bool CheckSessionId(const std::wstring& id, std::string& error) {
    if (!IsSessionId(id)) error = "not a session id: " + Utf8(id);
    else if (!PathExists(SessionPath(id))) error = "no session " + Utf8(id);
    return error.empty();
}

// ------------------------------------------------------------------ commands
bool List(const Options& options, JsonObject& result, std::string&) {
    std::wstring filter = options.Text(L"filter");
    JsonArray windows;
    for (auto& window : ListWindows())
        if (ContainsNoCase(window.title, filter) || ContainsNoCase(window.process, filter)) windows.Raw(WindowJson(window).Str());
    result.Raw("windows", windows.Str());
    return true;
}

bool Start(const Options& options, JsonObject& result, std::string& error) {
    // Checked here as well, so that a mistake is reported without starting a process.
    auto target = FindTarget(ReadTargetQuery(options), error);
    if (!target || !ReadRecordConfig(options, *target, error)) return false;
    LaunchResult launch = StartRecorder(options, target->hwnd);
    if (launch.session) result.Text("session", launch.id).Raw("status", launch.session->json.Dump());
    error = launch.error;
    return launch.ok;
}

// Runs in the background process that start and the GUI launch; also usable directly in a console.
bool Record(const Options& options, JsonObject& result, std::string& error) {
    std::wstring session = options.Text(L"session", NewSessionId());
    if (!IsSessionId(session)) {
        error = "not a session id: " + Utf8(session);
        return false;
    }
    auto target = FindTarget(ReadTargetQuery(options), error);
    auto config = target ? ReadRecordConfig(options, *target, error) : std::nullopt;
    if (!config) {
        ReportFailedStart(session, error);
        return false;
    }
    config->session = session;
    bool ok = RunRecorder(*config);
    if (auto finished = ReadSession(session)) {
        result.Raw("status", finished->json.Dump());
        error = finished->json.Text("error");
    }
    return ok;
}

bool Stop(const Options& options, JsonObject& result, std::string& error) {
    std::vector<std::wstring> ids;
    if (options.Has(L"session")) {
        ids.push_back(options.Text(L"session"));
        if (!CheckSessionId(ids[0], error)) return false;
    } else {
        for (auto& session : ActiveSessions()) ids.push_back(session.id);
    }
    if (ids.empty()) {
        error = "no active recording";
        return false;
    }
    // All are asked before any is waited for: one may take minutes to write its smaller copy.
    for (auto& id : ids) RequestStop(id);
    const ULONGLONG start = GetTickCount64();
    JsonArray stopped;
    for (auto& id : ids) {
        auto session = WaitForEnd(id, options.Number(L"timeout", 900) - (GetTickCount64() - start) / 1000.0);
        if (!session) {
            error = "cannot read session " + Utf8(id);
            continue;
        }
        stopped.Raw(session->json.Dump());
        if (session->State() != "finished") error = "session " + Utf8(id) + " is in state " + session->State();
    }
    result.Raw("stopped", stopped.Str());
    return error.empty();
}

bool Status(const Options& options, JsonObject& result, std::string& error) {
    std::vector<std::wstring> ids;
    if (!options.Has(L"session")) ids = SessionIds();
    else if (ids.push_back(options.Text(L"session")); !CheckSessionId(ids[0], error)) return false;
    JsonArray sessions;
    int left = options.Integer(L"limit", 10);
    for (size_t i = 0; i < ids.size() && left > 0; ++i) {
        auto session = ReadSession(ids[i]);
        if (!session || (options.IsOn(L"active") && !session->active)) continue;
        sessions.Raw(session->json.Dump());
        --left;
    }
    result.Raw("sessions", sessions.Str());
    return true;
}

bool Screenshot(const Options& options, JsonObject& result, std::string& error) {
    auto target = FindTarget(ReadTargetQuery(options), error);
    if (!target) return false;
    auto scene = ReadSceneOptions(options, *target, error);
    return scene && TakeScreenshot(*target, *scene, options.Text(L"out"), ReadPreview(options), result, error);
}

bool Compress(const Options& options, JsonObject& result, std::string& error) {
    std::wstring file;
    if (!ReadFileArgument(options, file, error)) return false;
    result.Text("output", FullPath(file));
    return CompressVideo(file, options.Text(L"out"), {options.Number(L"max-mb", 25), options.Integer(L"height", 1080), {}}, result, error);
}

bool Sheet(const Options& options, JsonObject& result, std::string& error) {
    std::wstring file;
    SheetSpec spec;
    if (!ReadFileArgument(options, file, error) || !ReadSheetSpec(options.Text(L"spec"), spec, error)) return false;
    constexpr std::pair<const wchar_t*, const wchar_t*> keys[] = {
        {L"from", L"from"}, {L"to", L"to"}, {L"every", L"every"}, {L"step-seconds", L"step"}, {L"count", L"count"}, {L"columns", L"cols"},
        {L"rows", L"rows"}, {L"thumb-width", L"width"}, {L"gap", L"gap"}, {L"background", L"bg"}, {L"max-frames", L"max-frames"}};
    for (auto& [option, key] : keys)
        if (options.Has(option) && !SetSheetValue(spec, key, options.Text(option), error)) return false;
    spec.labels = options.IsOn(L"labels", spec.labels);
    std::wstring output = options.Text(L"out");
    const bool replace = !output.empty();
    return MakeContactSheet(file, spec, output, replace, ReadPreview(options), result, error);
}

bool Analyze(const Options& options, JsonObject& result, std::string& error) {
    std::wstring file;
    if (!ReadFileArgument(options, file, error)) return false;
    AnalyzeOptions analyze;
    analyze.audio = options.IsOn(L"audio", true);
    analyze.windowSeconds = options.Number(L"window", 0.5);
    if (options.Has(L"frame-at")) analyze.frameAt = options.Number(L"frame-at", 0);
    analyze.framePng = options.Text(L"frame-png");
    std::vector<DWORD> frequencies;
    if (options.Has(L"freqs") && !ReadIds(options.Text(L"freqs"), frequencies)) {
        error = "--freqs: expected whole numbers in Hz separated by commas";
        return false;
    }
    analyze.frequencies.assign(frequencies.begin(), frequencies.end());
    return AnalyzeVideo(file, analyze, result, error);
}

bool ChangeSettings(const Options& options, JsonObject& result, std::string& error) {
    Settings settings = LoadSettings();
    for (auto& [name, value] : options.Values()) {
        std::wstring key = name;
        for (auto& c : key)
            if (c == L'-') c = L'_';
        if (value.empty() || value == L"default") {
            settings.erase(key);
            continue;
        }
        const OptionSpec* option = SettingOption(key);
        if (key == L"sheet" && value != L"true" && value != L"false") {
            error = "--sheet: expected true or false; the text goes into --sheet-spec";
            return false;
        }
        if (!CheckValue(*option, value, error)) return false;
        settings[key] = value;
    }
    if (!options.Values().empty() && !SaveSettings(settings)) {
        error = "cannot write " + Utf8(SettingsPath());
        return false;
    }
    JsonObject json;
    for (auto& [key, value] : settings) json.Text(Utf8(key), value);
    result.Raw("settings", json.Str());
    return true;
}

bool TestWindow(const Options& options, JsonObject& result, std::string& error) {
    TestWindowOptions test;
    test.title = options.Text(L"title", test.title);
    if (options.Has(L"color") && !ReadColor(options.Text(L"color"), test.color)) {
        error = "--color: expected r,g,b or #RRGGBB";
        return false;
    }
    test.x = options.Integer(L"x", test.x);
    test.y = options.Integer(L"y", test.y);
    test.width = options.Integer(L"width", test.width);
    test.height = options.Integer(L"height", test.height);
    test.toneHz = options.Number(L"tone", 0);
    test.amplitude = std::min(1.0, options.Number(L"amp", test.amplitude));
    test.continuousTone = options.Text(L"pattern") == L"continuous";
    test.topmost = options.IsOn(L"topmost");
    test.activate = options.IsOn(L"activate");
    test.secondWindow = options.IsOn(L"second-window");
    test.closeAt = options.Number(L"seconds", 0);
    test.resizeAt = options.Number(L"resize-at", 0);
    test.minimizeAt = options.Number(L"minimize-at", 0);
    test.hideAt = options.Number(L"hide-at", 0);
    test.minimized = options.IsOn(L"minimized");
    test.popupAt = options.Number(L"popup-at", 0);
    test.menuAt = options.Number(L"menu-at", 0);
    // The caller needs the handle while the window is open, so this command prints its result early.
    RunTestWindow(test, [](HWND window) {
        PrintLine(JsonObject().Bool("ok", true).Text("hwnd", HandleText(window)).Int("pid", GetCurrentProcessId()).Str());
    });
    (void)result;
    return true;
}
}  // namespace

std::span<const Command> Commands() {
    static const std::vector<Command> commands = {
        {L"list", "", "list the windows that can be recorded", {kListTable}, List},
        {L"start", "", "start recording in the background; prints a session id", {kTargetOptions, kSceneOptions, kRecordOptions, kSharedOptions}, Start, true},
        {L"stop", "", "stop one session, or every active session when no id is given, and complete the files", {kSessionTable, kStopTable}, Stop},
        {L"status", "", "show sessions, newest first", {kSessionTable, kStatusTable}, Status},
        {L"record", "", "record in this console until Ctrl+C or --max-seconds", {kTargetOptions, kSceneOptions, kRecordOptions, kSharedOptions, kSessionTable}, Record, true},
        {L"screenshot", "", "save a PNG of the target", {kTargetOptions, kSceneOptions, kScreenshotTable, kPreviewTable, kSharedOptions}, Screenshot, true},
        {L"compress", "<file.mp4>", "write a smaller copy; the original is not changed", {kFileTable, kCompressTable}, Compress},
        {L"sheet", "<file.mp4>", "write a contact sheet: frames of a time range in one PNG", {kFileTable, kSheetTable, kPreviewTable}, Sheet},
        {L"analyze", "<file.mp4>", "show streams, sound levels and one frame of a video", {kFileTable, kAnalyzeTable}, Analyze},
        {L"settings", "", "print or change the defaults shared with the GUI and the MCP server", {kSettingsTable}, ChangeSettings},
        {L"testwindow", "", "open a colored window with a tone, for tests", {kTestWindowTable}, TestWindow},
    };
    return commands;
}
