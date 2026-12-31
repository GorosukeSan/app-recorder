// Inspects an MP4: streams, sound level per window, tone levels and one decoded frame.
#pragma once
#include "core/json.h"

#include <optional>
#include <string>
#include <vector>

struct AnalyzeOptions {
    bool audio = true;
    double windowSeconds = 0.5;
    std::vector<double> frequencies;  // Hz
    std::optional<double> frameAt;    // seconds
    std::wstring framePng;
};
bool AnalyzeVideo(const std::wstring& path, const AnalyzeOptions& options, JsonObject& result, std::string& error);
