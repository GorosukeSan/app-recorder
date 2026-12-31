#include "session/launcher.h"

#include "core/files.h"
#include "core/text.h"
#include "session/record_options.h"

namespace {
constexpr ULONGLONG kStartTimeoutMs = 15000;

std::wstring RecorderCommand(const Options& options, HWND target, const std::wstring& id) {
    // The GUI starts the console program next to it.
    std::wstring command = QuoteArgument(ExeFolder() + L"\\AppRecorder.exe") + L" record";
    for (auto& [name, value] : options.Values()) {
        const OptionTable replaced[] = {kTargetOptions, kSharedOptions};
        if (FindOption(replaced, name) || name == L"session") continue;
        bool isPath = name == L"out" || name == L"out-dir";
        command += L" " + QuoteArgument(L"--" + name + L"=" + (isPath && !value.empty() ? FullPath(value) : value));
    }
    // The caller has already merged the settings.
    return command + L" --no-settings --hwnd=" + HandleText(target) + L" --session=" + id;
}

winrt::handle Launch(std::wstring command, std::string& error) {
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    // Leaving the job keeps the recording alive when a terminal or an agent ends everything it started. Some jobs do
    // not allow it; the recording then still works while the caller lives.
    for (DWORD job : {(DWORD)CREATE_BREAKAWAY_FROM_JOB, 0ul})
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | job, nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            return winrt::handle(process.hProcess);
        }
    error = "cannot start the recorder: " + Utf8(LastErrorText());
    return {};
}
}  // namespace

LaunchResult StartRecorder(const Options& options, HWND target) {
    LaunchResult result;
    result.id = NewSessionId();
    winrt::handle process = Launch(RecorderCommand(options, target, result.id), result.error);
    if (!process) return result;
    for (ULONGLONG deadline = GetTickCount64() + kStartTimeoutMs; GetTickCount64() < deadline;) {
        bool exited = WaitForSingleObject(process.get(), 50) == WAIT_OBJECT_0;
        result.session = ReadSession(result.id);
        if (exited || (result.session && result.session->State() != "starting")) break;
    }
    if (!result.session) {
        result.error = "the recorder did not report a state";
        return result;
    }
    // A very short --max-seconds can be over already.
    std::string state = result.session->State();
    result.ok = result.session->active ? state != "starting" : state == "finished";
    if (!result.ok) {
        result.error = result.session->json.Text("error");
        if (result.error.empty()) result.error = "the recorder is in state " + state;
    }
    return result;
}
