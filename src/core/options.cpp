#include "core/options.h"

#include "core/text.h"
#include "core/values.h"

const OptionSpec* FindOption(std::span<const OptionTable> tables, const std::wstring& name) {
    for (auto& table : tables)
        for (auto& option : table)
            if (name == option.name || (option.alias && name == option.alias)) return &option;
    return nullptr;
}

bool Options::IsOn(const std::wstring& name, bool fallback) const {
    auto it = values_.find(name);
    return it == values_.end() ? fallback : it->second != L"false";
}

std::wstring Options::Text(const std::wstring& name, const std::wstring& fallback) const {
    auto it = values_.find(name);
    return it == values_.end() ? fallback : it->second;
}

double Options::Number(const std::wstring& name, double fallback) const {
    auto it = values_.find(name);
    double value = 0;
    return it != values_.end() && ReadNumber(it->second, value) ? value : fallback;
}

bool CheckValue(const OptionSpec& option, const std::wstring& value, std::string& error) {
    bool isSwitch = value == L"true" || value == L"false";
    if (option.kind == OptionKind::Toggle) {
        if (isSwitch) return true;
        error = "--" + Utf8(option.name) + ": expected true or false";
        return false;
    }
    if (option.kind == OptionKind::Optional && isSwitch) return true;
    if (!option.rule || option.rule->accepts(value)) return true;
    error = "--" + Utf8(option.name) + ": expected " + option.rule->expects;
    return false;
}

bool ParseOptions(std::span<const std::wstring> arguments, std::span<const OptionTable> tables, size_t maxPositional, Options& out, std::string& error) {
    for (size_t i = 0; i < arguments.size(); ++i) {
        const std::wstring& argument = arguments[i];
        if (!argument.starts_with(L"--")) {
            if (out.positional.size() >= maxPositional) {
                error = "unexpected argument: " + Utf8(argument);
                return false;
            }
            out.positional.push_back(argument);
            continue;
        }
        size_t equals = argument.find(L'=');
        std::wstring name = argument.substr(2, equals == std::wstring::npos ? equals : equals - 2);
        std::wstring value = equals == std::wstring::npos ? L"" : argument.substr(equals + 1);
        bool hasValue = equals != std::wstring::npos;

        const OptionSpec* option = FindOption(tables, name);
        if (!option && name.starts_with(L"no-") && !hasValue) {
            option = FindOption(tables, name.substr(3));
            if (option && option->kind == OptionKind::Value) option = nullptr;
            value = L"false";
            hasValue = true;
        }
        if (!option) {
            error = "unknown option: --" + Utf8(name);
            return false;
        }
        if (!hasValue) {
            bool hasNext = i + 1 < arguments.size() && !arguments[i + 1].starts_with(L"--");
            bool nextIsSwitch = hasNext && (arguments[i + 1] == L"true" || arguments[i + 1] == L"false");
            if (option->kind == OptionKind::Toggle ? nextIsSwitch : hasNext) {
                value = arguments[++i];
            } else if (option->kind == OptionKind::Value) {
                error = "--" + Utf8(option->name) + " needs a value (write --" + Utf8(option->name) + "=VALUE when it starts with --)";
                return false;
            } else {
                value = L"true";
            }
        }
        if (!CheckValue(*option, value, error)) return false;
        out.Set(option->name, value);
    }
    return true;
}

std::wstring QuoteArgument(const std::wstring& argument) {
    if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) return argument;
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
        } else {
            // Backslashes are literal unless a quote follows; then each one must be doubled.
            if (c == L'"') out.append(backslashes + 1, L'\\');
            backslashes = 0;
        }
        out += c;
    }
    out.append(backslashes, L'\\');
    return out + L"\"";
}
