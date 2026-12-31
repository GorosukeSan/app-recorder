// Contact sheet: one PNG grid of frames from a range of an MP4, in time order. The video is never modified.
#pragma once
#include "core/json.h"
#include "tools/sheet_spec.h"

#include <string>

struct PreviewFile {  // optional downscaled copy, for example for a chat client
    std::wstring path;
    int maxSide = 1280;
};
std::wstring SheetPath(const std::wstring& video, size_t index, size_t count);  // <name>.sheet.png or <name>.sheet2.png
// Empty output: <name>.sheet.png. With replace off an existing file is kept and output becomes a free name.
bool MakeContactSheet(const std::wstring& video, const SheetSpec& spec, std::wstring& output, bool replace, const PreviewFile& preview, JsonObject& result, std::string& error);
