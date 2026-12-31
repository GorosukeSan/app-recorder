// settings.json: a flat object of strings shared by the GUI, the CLI and the MCP server.
#pragma once
#include <map>
#include <string>

using Settings = std::map<std::wstring, std::wstring>;

std::wstring SettingsPath();
Settings LoadSettings();    // a damaged file gives the keys that can still be read
bool SettingsAreDamaged();  // the file exists but is not a complete JSON object
bool SaveSettings(const Settings& settings);  // keeps a damaged file as settings.broken-<time>.json
