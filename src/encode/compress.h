// Smaller copy of an MP4: downscaled, with a bitrate chosen from the duration to stay under a size.
#pragma once
#include "core/json.h"

#include <functional>
#include <string>

struct CompressOptions {
    double maxMegabytes = 25;  // 1 MB = 1,000,000 bytes
    int maxHeight = 1080;
    std::function<bool()> cancelled;  // asked before every frame
};
// An empty output means <name>.small.mp4 next to the source, or a free name when that exists. A given output is replaced. The source is never modified.
bool CompressVideo(const std::wstring& source, const std::wstring& output, const CompressOptions& options, JsonObject& result, std::string& error);
