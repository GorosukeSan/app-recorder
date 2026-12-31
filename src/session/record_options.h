// Option tables of recordings and screenshots, and the shared settings that provide their defaults.
#pragma once
#include "capture/scene.h"
#include "core/options.h"
#include "core/settings.h"
#include "core/window_list.h"
#include "encode/compress.h"
#include "tools/sheet_spec.h"

#include <optional>
#include <string>
#include <vector>

extern const ValueRule kPositiveInteger, kPositiveNumber, kNotNegative, kProcessId, kPngFile;

extern const OptionTable kTargetOptions, kSceneOptions, kRecordOptions, kSharedOptions;

TargetQuery ReadTargetQuery(const Options& options);

// Keys of settings.json; key "max_seconds" is the default of option --max-seconds.
extern const std::vector<std::wstring> kSettingKeys;
const OptionSpec* SettingOption(const std::wstring& key);  // nullptr for an unknown key
bool ApplySettings(std::span<const OptionTable> tables, Options& options, std::string& error);  // fills what was not given

struct RecordConfig {
    std::wstring session, output;
    WindowInfo target;
    SceneOptions scene;
    int fps = 30;
    double maxSeconds = 0;       // 0 = no limit
    double bitrate = 0;          // bits per second; 0 = from the size
    bool audio = true, hardware = true;
    DWORD audioPid = 0;
    std::optional<CompressOptions> compress;
    std::vector<SheetSpec> sheets;
};
std::optional<RecordConfig> ReadRecordConfig(const Options& options, const WindowInfo& target, std::string& error);
