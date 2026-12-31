// Tests of the parts that need neither a desktop nor a video.
#include "capture/image.h"
#include "core/files.h"
#include "core/json.h"
#include "core/options.h"
#include "core/process.h"
#include "core/values.h"
#include "encode/mp4_writer.h"
#include "gui/gui_settings.h"
#include "gui/layout.h"
#include "gui/resource.h"
#include "session/record_options.h"
#include "session/session_store.h"
#include "tools/analyze.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
int failures = 0, checks = 0;
void Check(bool ok, const char* what, int line) {
    ++checks;
    if (ok) return;
    ++failures;
    std::printf("FAIL line %d: %s\n", line, what);
}
#define CHECK(condition) Check((condition), #condition, __LINE__)

using Words = std::vector<std::wstring>;
std::string error;

bool Parse(const Words& words, Options& options) {
    const OptionTable tables[] = {kTargetOptions, kSceneOptions, kRecordOptions, kSharedOptions};
    options = {};
    error.clear();
    return ParseOptions(words, tables, 0, options, error);
}

void TestOptions() {
    Options o;
    CHECK(Parse({L"--title", L"a b", L"--no-audio", L"--fps=60", L"--cursor", L"--sheet", L"--mode", L"fixed-is-not-a-mode"}, o) == false && error.find("--mode") != std::string::npos);
    CHECK(Parse({L"--title", L"a b", L"--no-audio", L"--fps=60", L"--cursor", L"--sheet", L"--margin", L"5"}, o));
    CHECK(o.Text(L"title") == L"a b" && !o.IsOn(L"audio", true) && o.Integer(L"fps", 0) == 60 && o.IsOn(L"cursor") && o.Text(L"sheet") == L"true" && o.Integer(L"margin", 0) == 5);
    CHECK(Parse({L"--sheet", L"2-3:every=5", L"--sheet-cols", L"4"}, o) && o.Text(L"sheet") == L"2-3:every=5" && o.Has(L"sheet-columns"));
    CHECK(Parse({L"--title=--no-audio"}, o) && o.Text(L"title") == L"--no-audio" && !o.Has(L"audio"));
    for (Words bad : {Words{L"--nope"}, {L"loose"}, {L"--fps"}, {L"--fps", L"0"}, {L"--fps", L"1.5"}, {L"--max-seconds", L"abc"}, {L"--no-title"}, {L"--crop", L"1,2,3"}, {L"--sheet=what"}, {L"--audio=maybe"}})
        CHECK(!Parse(bad, o) && !error.empty());
}

void TestQuoting() {
    const Words words = {L"plain", L"", L"with space", L"trailing\\", L"space and trailing \\\\", L"quote\" in \\\" it", L"a b\\c d\\", L"--x=\t"};
    std::wstring line = L"program";
    for (auto& word : words) line += L" " + QuoteArgument(word);
    int count = 0;
    wchar_t** read = CommandLineToArgvW(line.c_str(), &count);
    CHECK(count == (int)words.size() + 1);
    for (int i = 1; i < count; ++i) CHECK(words[i - 1] == read[i]);
    LocalFree(read);
}

void TestJson() {
    std::string text = JsonObject().Text("a", L"\u00E9\"\\\n\u3042").Int("n", -5).Real("r", 1.5).Bool("b", true).Str();
    JsonValue value;
    CHECK(ParseJson(text, value) && value.Text("a") == "\xC3\xA9\"\\\n\xE3\x81\x82" && value.Number("n") == -5 && value.Number("r") == 1.5);
    CHECK(value.Dump() == text && text.find('\n') == std::string::npos);
    CHECK(ParseJson("{\"k\":\"\\u3042\\ud83d\\ude00\"}", value) && value.Text("k") == "\xE3\x81\x82\xF0\x9F\x98\x80");
    CHECK(!ParseJson("{\"a\":\"1\",\"b\":\"x", value) && value.Text("a") == "1");
    CHECK(!ParseJson("", value) && !ParseJson("{} x", value));
    std::string deep(100000, '[');
    CHECK(!ParseJson(deep, value));
}

void TestValues() {
    uint32_t rgb = 0;
    SIZE size{};
    RECT rect{};
    double number = 0;
    CHECK(ReadColor(L"#FF8000", rgb) && rgb == 0xFF8000 && ReadColor(L"1,2,3", rgb) && rgb == 0x010203 && ReadColor(L"white", rgb) && rgb == 0xFFFFFF);
    CHECK(!ReadColor(L"#FF80", rgb) && !ReadColor(L"1,2,300", rgb) && ColorText(0x01FF00) == L"#01FF00");
    CHECK(ReadSize(L"1920x1080", size) && size.cx == 1920 && size.cy == 1080 && !ReadSize(L"1920", size) && !ReadSize(L"8x8", size) && ReadSize(L"4096x2304", size) && ReadSize(L"2304x4096", size) && !ReadSize(L"4096x2306", size) && !ReadSize(L"4096x4096", size) && !ReadSize(L"3840x3840", size) && !ReadSize(L"8192x8192", size));
    CHECK(ReadRect(L"1,2,30,40", rect) && !ReadRect(L"1,2,0,40", rect));
    CHECK(ReadNumber(L"2.5", number) && !ReadNumber(L"2.5s", number) && !ReadNumber(L"", number) && !ReadNumber(L"nan", number));
}

void TestSheetSpecs() {
    std::vector<SheetSpec> specs;
    CHECK(ReadSheetSpecs(L"2-3:every=5:cols=4; all:step=0.5:nolabels", specs, error) && specs.size() == 2);
    CHECK(specs[0].from == 2 && specs[0].to == 3 && specs[0].pick == SheetSpec::Pick::Every && specs[0].amount == 5 && specs[0].columns == 4 && specs[0].labels);
    CHECK(!specs[1].to && specs[1].pick == SheetSpec::Pick::Step && !specs[1].labels);
    for (auto* bad : {L"3-2", L"2-3:every=0", L"2-3:what=1", L"hello", L"2-3:cols=x"}) {
        specs.clear();
        CHECK(!ReadSheetSpecs(bad, specs, error));
    }
}

void TestRecordConfig() {
    WindowInfo target;
    target.process = L"Sample.exe";
    target.pid = 7;
    Options o;
    CHECK(Parse({L"--mode", L"foreground", L"--out", L"x.mp4", L"--compressed", L"--sheet", L"1-2:every=2", L"--sheet-from", L"3"}, o));
    auto config = ReadRecordConfig(o, target, error);
    CHECK(config && config->scene.mode == SceneMode::Foreground && config->scene.layout == SceneLayout::Fixed && config->fps == 30 && config->audioPid == 7);
    CHECK(config && config->compress && config->compress->maxMegabytes == 25 && config->sheets.size() == 2 && PathExists(config->output) == false);
    CHECK(Parse({}, o) && (config = ReadRecordConfig(o, target, error)) && config->scene.layout == SceneLayout::Fit && config->output.find(L"\\Sample_") != std::wstring::npos && config->sheets.empty());
    CHECK(Parse({L"--out", L"x.avi"}, o) && !ReadRecordConfig(o, target, error));
    target.minimized = true;
    error.clear();
    CHECK(Parse({L"--out", L"x.mp4"}, o) && !ReadRecordConfig(o, target, error) && error.find("minimized") != std::string::npos);
    error.clear();
    CHECK(Parse({L"--out", L"x.mp4", L"--mode=foreground"}, o) && !ReadRecordConfig(o, target, error));
    error.clear();
    CHECK(Parse({L"--out", L"x.mp4", L"--mode=composite"}, o) && ReadRecordConfig(o, target, error));
    for (auto& key : kSettingKeys) CHECK(SettingOption(key));
    CHECK(!SettingOption(L"gui_size"));
}

void TestSettings() {
    CHECK(SaveSettings({{L"fps", L"24"}, {L"follow_front", L"true"}, {L"sheet", L"true"}, {L"other", L"kept"}}));
    const OptionTable tables[] = {kSceneOptions, kRecordOptions, kSharedOptions};
    Options o;
    CHECK(Parse({L"--no-follow-front", L"--sheet-from", L"1"}, o) && ApplySettings(tables, o, error));
    CHECK(o.Integer(L"fps", 0) == 24 && !o.IsOn(L"follow-front") && !o.Has(L"sheet"));
    CHECK(Parse({L"--no-settings"}, o) && ApplySettings(tables, o, error) && !o.Has(L"fps"));
    CHECK(SaveSettings({{L"fps", L"fast"}}) && Parse({}, o) && !ApplySettings(tables, o, error) && error.find("settings.json") != std::string::npos);

    Settings before = {{L"fps", L"30"}, {L"margin", L"0"}, {L"layout", L"fit"}}, now = {{L"fps", L"60"}, {L"margin", L"0"}, {L"layout", L""}};
    CHECK((MergeEdits({{L"fps", L"15"}, {L"margin", L"12"}, {L"layout", L"fit"}}, before, now) == Settings{{L"fps", L"60"}, {L"margin", L"12"}}));
    Settings shown = WithDefaults({{L"fps", L"fast"}, {L"mode", L"composite"}});
    CHECK(shown[L"fps"] == L"30" && shown[L"mode"] == L"composite" && shown[L"audio"] == L"true");
    CHECK(OptionsFrom(shown).Text(L"mode") == L"composite" && !OptionsFrom(shown).Has(L"layout"));
}

void TestSessions() {
    CHECK(IsSessionId(NewSessionId()) && !IsSessionId(L"") && !IsSessionId(L"..\\x") && !IsSessionId(L"a.b"));
    DWORD pid = GetCurrentProcessId();
    CHECK(IsSameProcessRunning(pid, ProcessStartTime(pid)) && !IsSameProcessRunning(pid, 1));
    auto write = [](const wchar_t* id, uint64_t started) {
        WriteTextFile(SessionPath(id), JsonObject().Text("state", "recording").Int("recorder_pid", GetCurrentProcessId()).Text("recorder_started", std::to_string(started)).Str());
    };
    write(L"1", ProcessStartTime(pid));
    write(L"2", 1);
    CHECK(ActiveSessions().size() == 1 && ReadSession(L"1")->active && ReadSession(L"2")->State() == "dead" && !ReadSession(L"3"));
    CHECK((SessionIds() == Words{L"2", L"1"}));
}

void TestProcessTree() {
    const ProcessEntry all[] = {{10, 1, L"app.exe"}, {11, 10, L"helper.exe"}, {12, 11, L"deep.exe"}, {13, 10, L"older.exe"}, {20, 1, L"Explorer.EXE"}, {21, 20, L"music.exe"}, {30, 1, L"files.exe"}, {20, 30, L"Explorer.EXE"}};
    auto startTime = [](DWORD pid) -> uint64_t { return pid == 13 ? 1 : pid == 1 ? 0 : 100; };
    auto tree = [&](DWORD root) { return CollectTree(std::span(&root, 1), all, startTime); };
    CHECK((tree(10) == std::vector<DWORD>{10, 11, 12}));  // 13 is older than its parent, so it is not a child
    CHECK(tree(20) == std::vector<DWORD>{20});            // apps started from the taskbar do not belong to Explorer
    CHECK((tree(30) == std::vector<DWORD>{30, 20}));
    CHECK(StartsOtherApps(L"EXPLORER.exe") && !StartsOtherApps(L"explorer2.exe") && !StartsOtherApps(L""));
}

// The same picture as DrawImage, one pixel at a time and in floating point.
double Reference(const Image& src, const Placement& at, int cx, int cy, int channel) {
    const int samples = at.scale < 0.6 ? 2 : 1;
    double sum = 0;
    for (int j = 0; j < samples; ++j)
        for (int i = 0; i < samples; ++i) {
            double fx = std::clamp((cx + (i + 0.5) / samples - at.x) / at.scale - 0.5, 0.0, src.width - 1.0), fy = std::clamp((cy + (j + 0.5) / samples - at.y) / at.scale - 0.5, 0.0, src.height - 1.0);
            int x0 = (int)fx, y0 = (int)fy, x1 = std::min(x0 + 1, src.width - 1), y1 = std::min(y0 + 1, src.height - 1);
            double ax = fx - x0, ay = fy - y0;
            sum += (src.At(x0, y0)[channel] * (1 - ax) + src.At(x1, y0)[channel] * ax) * (1 - ay) + (src.At(x0, y1)[channel] * (1 - ax) + src.At(x1, y1)[channel] * ax) * ay;
        }
    return sum / (samples * samples);
}

void TestScaling() {
    std::srand(1);
    for (SIZE size : {SIZE{97, 61}, SIZE{1, 1}, SIZE{2, 300}})
        for (double scale : {0.11, 0.35, 0.59, 0.7, 1.0, 1.2, 3.7})
            for (bool blend : {false, true}) {
                Image src, canvas;
                src.Reset(size.cx, size.cy);
                for (size_t i = 0; i < src.pixels.size(); ++i) src.pixels[i] = (uint8_t)(blend ? i % 4 == 3 ? 128 : std::rand() % 129 : std::rand());
                canvas.Reset(300, 260);
                canvas.Fill(0x204060);
                const Placement at{7.3, -5.6, scale, {10, 0, 280, 250}, blend};
                DrawImage(canvas, src, at);
                double worst = 0;
                bool outside = true;
                for (int y = 0; y < canvas.height; ++y)
                    for (int x = 0; x < canvas.width; ++x) {
                        const uint8_t background[] = {0x60, 0x40, 0x20};
                        bool inside = x >= 10 && x < 280 && y < 250 && x >= 7 && x < std::ceil(at.x + size.cx * scale) && y < std::ceil(at.y + size.cy * scale);
                        for (int c = 0; c < 3; ++c) {
                            double expected = background[c];
                            if (inside) expected = Reference(src, at, x, y, c) + (blend ? expected * (255 - 128) / 255 : 0);
                            else outside = outside && canvas.At(x, y)[c] == background[c];
                            worst = std::max(worst, std::fabs(expected - canvas.At(x, y)[c]));
                        }
                    }
                CHECK(outside && worst < 2.01);
            }
}

void TestImages() {
    Image image, half;
    image.Reset(4, 2);
    image.Fill(0x102030);
    ResizeImage(image, half, 2, 1);
    CHECK(half.width == 2 && half.At(1, 0)[0] == 0x30 && half.At(1, 0)[1] == 0x20 && half.At(1, 0)[2] == 0x10);
    Image fitted = FitInside(image, 100, 100);
    CHECK(fitted.width == 4 && fitted.height == 2);
    fitted = FitInside(image, 2, 100);
    CHECK(fitted.width == 2 && fitted.height == 1);
}

void TestLayout() {
    for (double unit : {1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0})
        for (LayoutSize size : {kMinimumSize, kDefaultSize, LayoutSize{1900, 1000}}) {
            SIZE client{(LONG)(size.width * unit), (LONG)(size.height * unit)};
            auto rects = LayoutMainWindow(client, unit);
            for (auto& [id, r] : rects) {
                CHECK(r.left >= 0 && r.top >= 0 && r.right <= client.cx + 1 && r.bottom <= client.cy + 1 && r.right > r.left && r.bottom > r.top);
                for (auto& [other, s] : rects) {
                    RECT common;
                    if (id >= other || !IntersectRect(&common, &r, &s)) continue;
                    // Only a group box holds other controls, and it holds them completely.
                    bool group = id == IDC_CAPTURE_GROUP || id == IDC_OUTPUT_GROUP;
                    CHECK(group && EqualRect(&common, &s));
                }
            }
            CHECK(rects[IDC_PREVIEW].bottom - rects[IDC_PREVIEW].top > 100 * unit);
        }
}
std::wstring TestFile(const wchar_t* name) { return DataFolder() + L"\\" + name; }

void TestTemporaryFiles() {
    const std::wstring target = TestFile(L"video.mp4");
    std::wstring rescued, other;
    {
        TemporaryFile first, second;
        CHECK(first.Create(target, L".mp4") && second.Create(target, L".mp4") && first.Path() != second.Path() && HasPartial(target, L".mp4"));
        rescued = first.Path();
        other = second.Path();
        first.Keep();
    }
    CHECK(PathExists(rescued) && !PathExists(other));
    {
        TemporaryFile next;  // the same process id again: the kept file is neither used nor deleted
        CHECK(next.Create(target, L".mp4") && next.Path() != rescued);
    }
    CHECK(PathExists(rescued));

    WriteTextFile(target, "first");
    const auto before = IdentityOf(target);
    CHECK(before && before == IdentityOf(target));
    TemporaryFile late;
    CHECK(late.Create(target, L".mp4"));
    const std::wstring beside = late.MoveBeside(target);
    CHECK(beside == TestFile(L"video-2.mp4") && PathExists(beside) && ReadTextFile(target) == "first");
    WriteTextFile(target, "other");
    CHECK(before != IdentityOf(target));

    const std::wstring link = TestFile(L"link.mp4");
    CHECK(CreateHardLinkW(link.c_str(), target.c_str(), nullptr) && SameFile(link, target) && !SameFile(beside, target));
    CHECK(SameFile(TestFile(L"none.mp4"), TestFile(L"NONE.mp4")) && !SameFile(TestFile(L"none.mp4"), target));
    for (auto& path : {rescued, target, beside, link}) DeleteFileW(path.c_str());
}

// A file whose sound ends before the picture is valid.
void TestShortSound() {
    MediaRuntime media;
    const std::wstring path = TestFile(L"short sound.mp4"), png = TestFile(L"frame.png");
    VideoSettings video;
    video.width = 320;
    video.height = 240;
    video.rateNumerator = 10;
    video.bitrate = 500'000;
    video.hardware = false;
    Mp4Writer writer;
    if (HRESULT hr = writer.Open(path, video, 24000); FAILED(hr)) {
        std::printf("SKIP sound shorter than the picture: no encoder (0x%08lX)\n", hr);
        DeleteFileW(path.c_str());
        return;
    }
    const std::vector<uint8_t> picture(320 * 240 * 4, 128), silence(4800 * 4);
    for (int i = 0; i < 100; ++i) {
        CHECK(SUCCEEDED(writer.WriteVideo(picture.data(), picture.size(), i * 1'000'000ll, 1'000'000)));
        if (i < 50) CHECK(SUCCEEDED(writer.WriteAudio(silence.data(), silence.size(), i * 1'000'000ll, 1'000'000)));
    }
    CHECK(SUCCEEDED(writer.Finalize()));
    AnalyzeOptions options;
    options.frameAt = 8;
    options.framePng = png;
    JsonObject result;
    error.clear();
    CHECK(AnalyzeVideo(path, options, result, error) && error.empty());
    CHECK(result.Str().find("\"warning\"") != std::string::npos && PathExists(png));
    options.framePng = path;
    const int64_t size = FileSize(path);
    CHECK(!AnalyzeVideo(path, options, result, error) && FileSize(path) == size);
    DeleteFileW(path.c_str());
    DeleteFileW(png.c_str());
}
}  // namespace

int main() {
    winrt::init_apartment();
    // Settings and sessions of the user stay untouched.
    wchar_t folder[MAX_PATH];
    GetTempPathW(MAX_PATH, folder);
    std::wstring home = std::wstring(folder) + L"apprecorder_unit_" + std::to_wstring(GetCurrentProcessId());
    SetEnvironmentVariableW(L"APP_RECORDER_HOME", home.c_str());

    TestOptions();
    TestQuoting();
    TestJson();
    TestValues();
    TestSheetSpecs();
    TestRecordConfig();
    TestSettings();
    TestSessions();
    TestProcessTree();
    TestScaling();
    TestImages();
    TestLayout();
    TestTemporaryFiles();
    TestShortSound();

    for (auto* file : {L"\\sessions\\1.json", L"\\sessions\\2.json", L"\\settings.json"}) DeleteFileW((home + file).c_str());
    RemoveDirectoryW((home + L"\\sessions").c_str());
    RemoveDirectoryW(home.c_str());
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
