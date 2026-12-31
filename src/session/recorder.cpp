#include "session/recorder.h"

#include "audio/audio_track.h"
#include "audio/process_loopback.h"
#include "core/clock.h"
#include "core/files.h"
#include "core/process.h"
#include "core/text.h"
#include "encode/mp4_writer.h"
#include "session/session_store.h"
#include "session/shutdown_guard.h"
#include "tools/contact_sheet.h"

#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <format>
#include <memory>
#include <mutex>

namespace {
constexpr UINT32 kAudioBytesPerSecond = 24000;  // 192 kbps
constexpr int kMaxFramesBehind = 3;             // later than this, frames are dropped instead of written late
constexpr ULONGLONG kStatusIntervalMs = 1000;

HANDLE g_stop = nullptr, g_finished = nullptr;
std::atomic<bool> g_leaveOutExtras{false};  // little time is left: the recording itself comes first

// Windows ends the process soon after the caller returns, which would leave a broken MP4.
void FinishNow() {
    g_leaveOutExtras = true;
    SetEvent(g_stop);
    WaitForSingleObject(g_finished, INFINITE);
}

BOOL WINAPI OnConsoleEvent(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) SetEvent(g_stop);
    else FinishNow();
    return TRUE;
}

struct TimerResolution {
    TimerResolution() { timeBeginPeriod(1); }
    ~TimerResolution() { timeEndPeriod(1); }
};

class Recorder {
public:
    explicit Recorder(const RecordConfig& config)
        : config_(config), output_(config.output), audio_([this](const int16_t* samples, int64_t frames, int64_t time, int64_t duration) {
              Check("writing sound", writer_.WriteAudio(samples, (size_t)frames * kAudioFrameBytes, time, duration));
          }) {
        GetLocalTime(&startedAt_);
    }

    bool Run() {
        winrt::handle stop(CreateEventW(nullptr, TRUE, FALSE, StopEventName(config_.session).c_str()));
        winrt::handle finished(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        g_stop = stop.get();
        g_finished = finished.get();
        SetConsoleCtrlHandler(OnConsoleEvent, TRUE);
        ShutdownGuard shutdown(FinishNow);
        SaveState("starting");
        try {
            if (Prepare()) {
                Capture(stop.get());
                Complete();
                WriteExtras();
            }
        } catch (winrt::hresult_error const& e) {
            Fail(Utf8(std::wstring(e.message())));
        } catch (std::exception const& e) {
            Fail(e.what());
        }
        bool ok = Error().empty();
        SaveState(ok ? "finished" : "error");
        SetEvent(finished.get());
        SetConsoleCtrlHandler(OnConsoleEvent, FALSE);
        return ok;
    }

private:
    // ---- errors: the first one counts; audio threads report too
    void Fail(const std::string& message) {
        std::lock_guard lock(errorMutex_);
        if (error_.empty()) error_ = message;
    }
    void Check(const char* step, HRESULT hr) {
        if (FAILED(hr)) Fail(std::string(step) + " failed " + HexCode(hr));
    }
    std::string Error() {
        std::lock_guard lock(errorMutex_);
        return error_;
    }

    // ---- setup
    void StartAudio() {
        auto add = [&](DWORD pid, const std::string& label) {
            auto report = [&](const std::string& error) { audioError_ += (audioError_.empty() ? "" : "; ") + label + error; };  // the picture and the other sources go on
            if (StartsOtherApps(ProcessName(pid)))
                return report("the sound of explorer.exe is not recorded, because Windows would add the sound of every app started from the taskbar or the desktop");
            auto source = std::make_unique<ProcessLoopback>(
                [this](const int16_t* samples, uint32_t frames, int64_t time, bool silent) { audio_.OnPacket(samples, frames, time, silent); },
                [this] { audio_.OnIdle(); });
            std::string error;
            if (source->Start(pid, error)) sources_.push_back(std::move(source));
            else report(error);
        };
        add(config_.audioPid, "");
        const DWORD main[] = {config_.audioPid};
        auto covered = ProcessTree(main);
        for (DWORD pid : config_.scene.extraPids) {
            // A child process is already part of the main source; adding it again would double its sound.
            if (std::find(covered.begin(), covered.end(), pid) != covered.end()) continue;
            add(pid, "also-pid " + std::to_string(pid) + ": ");
            const DWORD root[] = {pid};
            auto tree = ProcessTree(root);
            covered.insert(covered.end(), tree.begin(), tree.end());
        }
    }

    bool OpenWriter() {
        VideoSettings video;
        video.width = scene_.Size().cx;
        video.height = scene_.Size().cy;
        video.rateNumerator = (UINT32)config_.fps;
        double automatic = std::clamp((double)video.width * video.height * config_.fps * 0.12, 2e6, 40e6);
        video.bitrate = (UINT32)(config_.bitrate > 0 ? std::clamp(config_.bitrate, 1e5, 4e8) : automatic);
        if (!file_.Create(config_.output, L".mp4")) {
            Fail("cannot write next to " + Utf8(config_.output) + ": " + Utf8(LastErrorText()));
            return false;
        }
        HRESULT hr = E_FAIL;
        for (bool hardware : {true, false}) {
            if (hardware && !config_.hardware) continue;
            hardware_ = video.hardware = hardware;
            if (FAILED(hr = writer_.Open(file_.Path(), video, sources_.empty() ? 0 : kAudioBytesPerSecond))) continue;
            file_.Keep();  // from now on it holds a recording
            return true;
        }
        file_.Delete();
        Check(std::format("creating a video of {}x{} at {} frames per second (the encoder may accept a smaller canvas or fewer frames)", video.width, video.height, config_.fps).c_str(), hr);
        return false;
    }

    bool Prepare() {
        std::string error;
        CreateParentFolders(config_.output);
        // Found out now and not after the recording.
        older_ = IdentityOf(config_.output);
        if (older_ || PathExists(config_.output)) {
            winrt::file_handle old(CreateFileW(config_.output.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
            if (!old || (GetFileAttributesW(config_.output.c_str()) & FILE_ATTRIBUTE_READONLY)) {
                Fail("cannot replace " + Utf8(config_.output) + ": it is in use or write-protected");
                return false;
            }
        }
        if (!scene_.Start(config_.scene, error)) {
            Fail(error);
            return false;
        }
        if (config_.audio) StartAudio();
        return OpenWriter();
    }

    // ---- recording
    const char* StopReason(HANDLE stop, int64_t now) {
        if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) return "stopped";
        if (scene_.Ended()) return "window_closed";
        if (config_.maxSeconds > 0 && now >= (int64_t)(config_.maxSeconds * kTicksPerSecond)) return "max_seconds";
        if (!Error().empty()) return "error";  // for example a full disk
        return nullptr;
    }

    void Capture(HANDLE stop) {
        TimerResolution resolution;
        start_ = NowTicks();
        audio_.Begin(start_, sources_.size() > 1);
        SaveState("recording");
        ULONGLONG lastStatus = GetTickCount64();
        Image picture;
        scene_.Update();
        scene_.Render(picture);
        auto timeOf = [&](int64_t frame) { return frame * kTicksPerSecond / config_.fps; };
        for (int64_t frame = 0;;) {
            int64_t now = NowTicks() - start_;
            if (const char* reason = StopReason(stop, now)) {
                stopReason_ = reason;
                length_ = timeOf(frame);
                return;
            }
            if (now < timeOf(frame)) {
                WaitForSingleObject(stop, (DWORD)std::clamp<int64_t>((timeOf(frame) - now) / 10000, 1, 50));
                continue;
            }
            if (now > timeOf(frame + kMaxFramesBehind)) {
                const int64_t due = now * config_.fps / kTicksPerSecond;
                droppedFrames_ += due - frame;
                frame = due;
            }
            if (scene_.Update()) scene_.Render(picture);
            Check("writing the picture", writer_.WriteVideo(picture.pixels.data(), picture.pixels.size(), timeOf(frame), timeOf(1)));
            ++videoFrames_;
            ++frame;
            if (GetTickCount64() - lastStatus >= kStatusIntervalMs) {
                lastStatus = GetTickCount64();
                SaveState("recording");
            }
        }
    }

    // ---- after the recording
    void Complete() {
        SaveState("finalizing");
        for (auto& source : sources_) source->Stop();
        audio_.Finish(length_);
        audioSeconds_ = audio_.Seconds();
        windows_ = scene_.WindowCount();
        scene_.Stop();
        // The file gets its name only now, so that a failed recording never costs an older one of the same name.
        const HRESULT hr = writer_.Finalize();
        Check("completing the video file", hr);
        if (FAILED(hr)) return;
        GiveFinalName();
    }

    // Only the file that was there at the start may be replaced. Anything newer, such as the recording of another session
    // with the same output, is kept, and this recording gets a free name. So does one that an error may have damaged.
    void GiveFinalName() {
        winrt::handle turn(CreateMutexW(nullptr, FALSE, L"Local\\AppRecorderOpen.FinalName"));  // between looking and replacing no other session may finish
        const DWORD wait = turn ? WaitForSingleObject(turn.get(), 10'000) : WAIT_FAILED;
        const bool alone = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        const bool intact = Error().empty();
        bool done = alone && intact && older_ && IdentityOf(config_.output) == older_ && file_.MoveTo(config_.output);
        if (!done) {
            std::wstring name = file_.MoveBeside(config_.output);
            done = !name.empty();
            if (done) output_ = name;
        }
        if (alone) ReleaseMutex(turn.get());
        if (!done) Fail("cannot create " + Utf8(config_.output) + "; the recording is complete and is in " + Utf8(file_.Path()));
        finished_ = done;
        if (done && output_ != config_.output)
            warning_ = Utf8(config_.output) + (intact ? " was written or opened by someone else during the recording and was left alone" : " was kept because of the error") + "; this recording is in " + Utf8(output_);
    }

    void WriteExtras() {  // problems here do not make the recording itself fail
        if (!Error().empty()) return;
        if (config_.compress) {
            SaveState("compressing");
            CompressOptions options = *config_.compress;
            options.cancelled = [] { return g_leaveOutExtras.load(); };
            CompressVideo(output_, L"", options, compressed_, compressedError_);
        }
        const size_t count = config_.sheets.size();
        if (count) SaveState("sheet");
        for (size_t i = 0; i < count; ++i) {
            if (g_leaveOutExtras) {
                sheetError_ = "Windows is shutting down";
                break;
            }
            std::wstring path = SheetPath(output_, i, count);
            JsonObject sheet;
            std::string error;
            if (MakeContactSheet(output_, config_.sheets[i], path, false, {}, sheet, error)) {
                if (sheetOutput_.empty()) sheetOutput_ = path;
                sheetOutputs_.Raw(JsonQuote(path));
                sheets_.Raw(sheet.Str());
            } else {
                sheetError_ += (sheetError_.empty() ? "" : "; ") + (count > 1 ? "sheet " + std::to_string(i + 1) + ": " : "") + error;
            }
        }
    }

    // ---- session file
    void SaveState(const char* state) {
        double elapsed = length_ >= 0 ? (double)length_ : start_ ? (double)(NowTicks() - start_) : 0;
        uint64_t packets = 0;
        for (auto& source : sources_) packets += source->Packets();
        SYSTEMTIME& t = startedAt_;
        JsonObject json;
        json.Text("session", config_.session).Text("state", state)
            .Int("recorder_pid", GetCurrentProcessId()).Text("recorder_started", std::to_string(ProcessStartTime(GetCurrentProcessId())))
            .Text("output", output_)
            .Text("started_at", std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond))
            .Real("elapsed_seconds", elapsed / kTicksPerSecond).Int("fps", config_.fps).Int("width", scene_.Size().cx).Int("height", scene_.Size().cy)
            .Int("video_frames", videoFrames_).Int("dropped_frames", droppedFrames_).Int("captured_frames", (int64_t)scene_.Frames()).Text("mode", SceneModeName(config_.scene.mode))
            .Int("windows", (int64_t)windows_.value_or(scene_.WindowCount())).Bool("audio", !sources_.empty()).Int("audio_pid", config_.audioPid)
            .Real("audio_seconds", audioSeconds_.value_or(audio_.Seconds())).Int("audio_packets", (int64_t)packets).Real("max_seconds", config_.maxSeconds)
            .Int("file_size", std::max<int64_t>(0, FileSize(finished_ ? output_ : file_.Path()))).Bool("hardware_transforms", hardware_)
            .Bool("border_disabled", scene_.BorderDisabled()).Raw("target", WindowJson(config_.target).Str());
        const SIZE asked = config_.scene.canvas, made = scene_.Size();
        if (asked.cx && made.cx && (asked.cx != made.cx || asked.cy != made.cy)) json.Text("requested_canvas", std::format("{}x{}", asked.cx, asked.cy));
        if (!finished_ && !file_.Path().empty()) json.Text("partial_file", file_.Path());
        if (!warning_.empty()) json.Text("warning", warning_);
        if (!audioError_.empty()) json.Text("audio_error", audioError_);
        if (std::string error = Error(); !error.empty()) json.Text("error", error);
        if (!stopReason_.empty()) json.Text("stop_reason", stopReason_);
        if (config_.compress) json.Bool("compressed", true);
        json.Merge(compressed_);
        if (!compressedError_.empty()) json.Text("compressed_error", compressedError_);
        if (!config_.sheets.empty()) json.Bool("sheet", true);
        if (!sheetOutput_.empty()) json.Text("sheet_output", sheetOutput_).Raw("sheet_outputs", sheetOutputs_.Str()).Raw("sheets", sheets_.Str());
        if (!sheetError_.empty()) json.Text("sheet_error", sheetError_);
        WriteTextFile(SessionPath(config_.session), json.Str());
    }

    const RecordConfig& config_;
    TemporaryFile file_;                 // in use until the recording is complete
    std::optional<FileIdentity> older_;  // the file that this recording replaces
    std::wstring output_;                // differs from the wanted name when that was taken in the meantime
    std::string warning_;
    bool finished_ = false;  // the file has its final name
    SYSTEMTIME startedAt_{};
    std::mutex errorMutex_;
    std::string error_, audioError_, stopReason_;

    Scene scene_;
    Mp4Writer writer_;
    AudioTrack audio_;
    std::vector<std::unique_ptr<ProcessLoopback>> sources_;  // declared last of these: their threads use the members above
    bool hardware_ = true;
    int64_t start_ = 0, length_ = -1;  // 100 ns; length is known once the capture has ended
    int64_t videoFrames_ = 0, droppedFrames_ = 0;
    std::optional<double> audioSeconds_;
    std::optional<size_t> windows_;

    JsonObject compressed_;
    std::string compressedError_, sheetError_;
    std::wstring sheetOutput_;
    JsonArray sheetOutputs_, sheets_;
};
}  // namespace

bool RunRecorder(const RecordConfig& config) {
    RemoveOldSessions();
    return Recorder(config).Run();
}

void ReportFailedStart(const std::wstring& session, const std::string& error) {
    WriteTextFile(SessionPath(session), JsonObject().Text("session", session).Text("state", "error").Text("error", error).Str());
}
