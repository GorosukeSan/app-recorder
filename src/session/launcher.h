// Starts a recording in a separate background process, so that it outlives the CLI call or the GUI window.
#pragma once
#include "core/options.h"
#include "session/session_store.h"

struct LaunchResult {
    bool ok = false;
    std::wstring id;
    std::optional<Session> session;  // missing when the process did not even report a state
    std::string error;
};
LaunchResult StartRecorder(const Options& options, HWND target);
