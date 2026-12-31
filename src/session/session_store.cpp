#include "session/session_store.h"

#include "core/files.h"
#include "core/process.h"
#include "core/text.h"

#include <algorithm>
#include <format>

namespace {
constexpr size_t kKeptSessions = 200;

DWORD RecorderPid(const JsonValue& json) { return (DWORD)json.Number("recorder_pid"); }

bool IsRecorderRunning(const JsonValue& json) {
    return IsSameProcessRunning(RecorderPid(json), std::strtoull(json.Text("recorder_started").c_str(), nullptr, 10));
}
}  // namespace

std::wstring Session::Output() const { return Wide(json.Text("output")); }

std::wstring NewSessionId() { return std::format(L"{}-{:05}-{}", Timestamp(), GetTickCount64() % 100000, GetCurrentProcessId()); }

bool IsSessionId(const std::wstring& text) {
    // The id becomes a file name, so nothing that could lead to another folder is allowed.
    return !text.empty() && text.size() <= 64 && text.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_") == std::wstring::npos;
}

std::wstring SessionPath(const std::wstring& id) { return SessionsFolder() + L"\\" + id + L".json"; }
std::wstring StopEventName(const std::wstring& id) { return L"Local\\AppRecorderOpen.Stop." + id; }

std::optional<Session> ReadSession(const std::wstring& id) {
    if (!IsSessionId(id)) return std::nullopt;
    auto text = ReadTextFile(SessionPath(id));
    Session session{id};
    if (!text || !ParseJson(*text, session.json)) return std::nullopt;
    std::string state = session.State();
    if (state == "finished" || state == "error") return session;
    session.active = IsRecorderRunning(session.json);
    if (!session.active) {
        // The recorder may have finished between the two checks.
        text = ReadTextFile(SessionPath(id));
        if (text) ParseJson(*text, session.json);
        state = session.State();
        if (state != "finished" && state != "error") session.json.Set("state", "dead");
    }
    return session;
}

std::vector<std::wstring> SessionIds() {
    std::vector<std::wstring> ids;
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((SessionsFolder() + L"\\*.json").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return ids;
    do {
        std::wstring name = found.cFileName;
        ids.push_back(name.substr(0, name.find_last_of(L'.')));
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(ids.rbegin(), ids.rend());  // ids start with the date and time
    return ids;
}

std::vector<Session> ActiveSessions() {
    std::vector<Session> active;
    for (auto& id : SessionIds())
        if (auto session = ReadSession(id); session && session->active) active.push_back(std::move(*session));
    return active;
}

std::wstring LastFinishedOutput() {
    for (auto& id : SessionIds())
        if (auto session = ReadSession(id); session && session->State() == "finished" && PathExists(session->Output())) return session->Output();
    return {};
}

void RemoveOldSessions() {
    auto ids = SessionIds();
    for (size_t i = kKeptSessions; i < ids.size(); ++i)
        if (auto session = ReadSession(ids[i]); session && !session->active) DeleteFileW(SessionPath(ids[i]).c_str());
}

void RequestStop(const std::wstring& id) {
    if (winrt::handle stop{OpenEventW(EVENT_MODIFY_STATE, FALSE, StopEventName(id).c_str())}) SetEvent(stop.get());
}

std::optional<Session> WaitForEnd(const std::wstring& id, double seconds) {
    auto session = ReadSession(id);
    if (!session || !session->active) return session;
    winrt::handle recorder(OpenProcess(SYNCHRONIZE, FALSE, RecorderPid(session->json)));
    if (recorder) WaitForSingleObject(recorder.get(), (DWORD)(std::clamp(seconds, 0.0, 86400.0) * 1000));
    return ReadSession(id);
}
