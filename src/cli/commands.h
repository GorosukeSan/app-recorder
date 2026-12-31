// The command table of AppRecorder.exe. Every command prints one line of JSON.
#pragma once
#include "core/json.h"
#include "core/options.h"

#include <span>
#include <string>
#include <vector>

// Fills the result; returns false and an error, or a result that says what failed.
using CommandHandler = bool (*)(const Options& options, JsonObject& result, std::string& error);

struct Command {
    const wchar_t* name;
    const char* argument;    // positional argument in the usage text, empty when there is none
    const char* summary;
    std::vector<OptionTable> tables;
    CommandHandler run;
    bool usesSettings = false;  // options that are not given come from settings.json
};
std::span<const Command> Commands();
void PrintLine(const std::string& text);  // UTF-8 to stdout
