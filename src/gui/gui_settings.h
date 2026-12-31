// The settings that the GUI shows, merged into settings.json without undoing what the CLI or the MCP server changed.
#pragma once
#include "core/options.h"
#include "core/settings.h"

#include <span>
#include <string>

Settings WithDefaults(Settings settings);  // fills the keys of the GUI that are missing or cannot be used

// Options for the engine from shown values; keys: only these, or all recording settings when empty.
Options OptionsFrom(const Settings& values, std::span<const wchar_t* const> keys = {});

// Changes made since `before` go over what is in the file now.
Settings MergeEdits(const Settings& file, const Settings& before, const Settings& now);
