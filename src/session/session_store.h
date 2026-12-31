// Session files: every recorder process writes its state to <data folder>\sessions\<id>.json, so that the CLI, the GUI and
// the MCP server can find, watch and stop recordings that something else started.
#pragma once
#include "core/json.h"

#include <optional>
#include <string>
#include <vector>

struct Session {
    std::wstring id;
    JsonValue json;
    bool active = false;  // the recorder process is still working on it

    std::string State() const { return json.Text("state"); }  // "dead" when the recorder ended without finishing
    std::wstring Output() const;
};

std::wstring NewSessionId();
bool IsSessionId(const std::wstring& text);
std::wstring SessionPath(const std::wstring& id);
std::wstring StopEventName(const std::wstring& id);

std::optional<Session> ReadSession(const std::wstring& id);
std::vector<std::wstring> SessionIds();       // newest first
std::vector<Session> ActiveSessions();        // newest first
std::wstring LastFinishedOutput();            // newest finished recording whose file still exists
void RemoveOldSessions();                     // keeps the newest 200 session files; recordings are never touched

void RequestStop(const std::wstring& id);  // returns at once; does nothing when the session is over
std::optional<Session> WaitForEnd(const std::wstring& id, double seconds);  // until its files are complete; gives the last state
