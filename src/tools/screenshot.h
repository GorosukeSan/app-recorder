#pragma once
#include "capture/scene.h"
#include "tools/contact_sheet.h"

// PNG of the target with the same scene options as a recording. An empty output means the Pictures folder.
bool TakeScreenshot(const WindowInfo& target, const SceneOptions& options, const std::wstring& output, const PreviewFile& preview, JsonObject& result, std::string& error);
