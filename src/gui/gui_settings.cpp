#include "gui/gui_settings.h"

#include "core/files.h"
#include "session/record_options.h"

#include <algorithm>

Settings WithDefaults(Settings settings) {
    const std::pair<const wchar_t*, std::wstring> defaults[] = {
        {L"mode", L"window"}, {L"canvas", L"auto"}, {L"layout", L""}, {L"margin", L"0"}, {L"background", L"#000000"}, {L"follow_front", L"false"},
        {L"cursor", L"false"}, {L"audio", L"true"}, {L"fps", L"30"}, {L"max_seconds", L"0"}, {L"out_dir", DefaultOutputFolder(MediaFolder::Videos)},
        {L"compressed", L"false"}, {L"compressed_max_mb", L"25"}, {L"compressed_height", L"1080"}, {L"sheet", L"false"}, {L"sheet_spec", kDefaultSheetSpec}};
    for (auto& [key, value] : defaults) {
        std::string error;
        std::wstring& current = settings[key];
        if (current.empty() || !CheckValue(*SettingOption(key), current, error)) current = value;
    }
    return settings;
}

Options OptionsFrom(const Settings& values, std::span<const wchar_t* const> keys) {
    Options options;
    for (auto& [key, value] : values) {
        const OptionSpec* option = SettingOption(key);
        bool wanted = keys.empty() || std::find(keys.begin(), keys.end(), key) != keys.end();
        if (option && wanted && !value.empty()) options.Set(option->name, value);
    }
    return options;
}

Settings MergeEdits(const Settings& file, const Settings& before, const Settings& now) {
    Settings merged = file;
    for (auto& [key, value] : now) {
        auto old = before.find(key);
        if (old != before.end() && old->second == value) continue;
        if (value.empty()) merged.erase(key);
        else merged[key] = value;
    }
    return merged;
}
