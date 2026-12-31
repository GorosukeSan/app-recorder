#include "core/settings.h"

#include "core/files.h"
#include "core/json.h"
#include "core/text.h"

std::wstring SettingsPath() { return DataFolder() + L"\\settings.json"; }

static bool ReadSettings(JsonValue& json) {
    auto text = ReadTextFile(SettingsPath());
    if (!text) return !PathExists(SettingsPath());
    return ParseJson(*text, json) && json.type == JsonValue::Type::Object;
}

Settings LoadSettings() {
    JsonValue json;
    ReadSettings(json);
    Settings settings;
    for (auto& [key, value] : json.members) settings[Wide(key)] = Wide(value.text);
    return settings;
}

bool SettingsAreDamaged() {
    JsonValue json;
    return !ReadSettings(json);
}

bool SaveSettings(const Settings& settings) {
    if (SettingsAreDamaged()) {
        std::wstring kept = DataFolder() + L"\\settings.broken-" + Timestamp() + L".json";
        if (!CopyFileW(SettingsPath().c_str(), kept.c_str(), FALSE)) return false;
    }
    std::string text = "{\n";
    for (auto& [key, value] : settings) text += (text.size() > 2 ? ",\n  " : "  ") + JsonQuote(key) + ": " + JsonQuote(value);
    return WriteTextFile(SettingsPath(), text + "\n}\n");
}
