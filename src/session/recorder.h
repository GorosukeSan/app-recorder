#pragma once
#include "session/record_options.h"

// Records until the stop event, Ctrl+C, the time limit or the end of the window. Writes the session file while running.
// Returns true when the MP4 was completed.
bool RunRecorder(const RecordConfig& config);

// Leaves a session file with the reason, for a recording that could not even be configured.
void ReportFailedStart(const std::wstring& session, const std::string& error);
