#include "cli/commands.h"
#include "core/text.h"
#include "encode/media.h"
#include "session/record_options.h"
#include "version.h"

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <cstdio>
#include <format>

namespace {
std::string OptionText(const OptionSpec& option) {
    std::string name = Utf8(option.name);
    switch (option.kind) {
    case OptionKind::Toggle: return "--[no-]" + name;
    case OptionKind::Optional: return "--[no-]" + name + " [" + option.placeholder + "]";
    default: return "--" + name + " " + option.placeholder;
    }
}

std::string Overview() {
    std::string text = "AppRecorder " APP_RECORDER_VERSION " - records the windows and the sound of one application\n\nUsage: AppRecorder <command> [options]\n\n";
    for (auto& command : Commands()) text += std::format("  {:<11} {}\n", Utf8(command.name), command.summary);
    return text + "\nAppRecorder help <command> shows its options. Every command prints one line of JSON.\n";
}

std::string CommandHelp(const Command& command) {
    std::string text = std::format("Usage: AppRecorder {} {}{}[options]\n\n{}\n\n", Utf8(command.name), command.argument, *command.argument ? " " : "", command.summary);
    for (auto& table : command.tables)
        for (auto& option : table) {
            std::string line = std::format("  {:<28} {}", OptionText(option), option.help);
            text += line.substr(0, line.find_last_not_of(' ') + 1) + "\n";
        }
    return text;
}

const Command* FindCommand(const std::wstring& name) {
    auto commands = Commands();
    auto it = std::find_if(commands.begin(), commands.end(), [&](auto& command) { return name == command.name; });
    return it == commands.end() ? nullptr : &*it;
}

int Help(std::span<const std::wstring> arguments) {
    const Command* command = arguments.empty() ? nullptr : FindCommand(arguments[0]);
    std::fputs((command ? CommandHelp(*command) : Overview()).c_str(), stdout);
    return 0;
}

int Finish(bool ok, const JsonObject& result, const std::string& error) {
    JsonObject line;
    line.Bool("ok", ok);
    if (!error.empty()) line.Text("error", error);
    PrintLine(line.Merge(result).Str());
    return ok ? 0 : 1;
}

int Run(const std::wstring& name, std::span<const std::wstring> arguments) {
    JsonObject result;
    std::string error;
    const Command* command = FindCommand(name);
    if (!command) return Finish(false, result, "unknown command: " + Utf8(name));
    Options options;
    if (!ParseOptions(arguments, command->tables, *command->argument ? 1 : 0, options, error)) return Finish(false, result, error);
    if (command->usesSettings && !ApplySettings(command->tables, options, error)) return Finish(false, result, error);
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        MediaRuntime media;
        bool ok = command->run(options, result, error);
        // testwindow has printed its line already.
        return ok && result.Empty() ? 0 : Finish(ok, result, error);
    } catch (winrt::hresult_error const& e) {
        return Finish(false, {}, Utf8(std::wstring(e.message())) + " (" + HexCode(e.code()) + ")");
    } catch (std::exception const& e) {
        return Finish(false, {}, e.what());
    }
}
}  // namespace

int wmain(int count, wchar_t** values) {
    _setmode(_fileno(stdout), _O_BINARY);
    std::vector<std::wstring> arguments(values + 1, values + count);
    if (arguments.empty()) {
        std::fputs(Overview().c_str(), stdout);
        return 1;
    }
    std::wstring command = arguments[0];
    std::span rest = std::span(arguments).subspan(1);
    if (command == L"help" || command == L"--help") return Help(rest);
    if (command == L"version" || command == L"--version") return Finish(true, JsonObject().Text("version", APP_RECORDER_VERSION), "");
    if (std::find(rest.begin(), rest.end(), L"--help") != rest.end()) return Help(std::span(&command, 1));
    return Run(command, rest);
}
