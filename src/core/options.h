// Declarative command-line options. A command lists the tables it accepts; everything else is rejected.
#pragma once
#include <map>
#include <span>
#include <string>
#include <vector>

struct ValueRule {
    bool (*accepts)(const std::wstring&);
    const char* expects;  // completes "expected ..."
};

enum class OptionKind {
    Toggle,    // --name / --no-name / --name=true|false
    Value,     // --name VALUE / --name=VALUE
    Optional,  // --name [VALUE] / --no-name
};

struct OptionSpec {
    const wchar_t* name;
    OptionKind kind;
    const ValueRule* rule;       // nullptr accepts any text
    const char* placeholder;     // shown in the usage text
    const char* help;            // empty: accepted but not shown
    const wchar_t* alias = nullptr;
};
using OptionTable = std::span<const OptionSpec>;

const OptionSpec* FindOption(std::span<const OptionTable> tables, const std::wstring& name);

class Options {
public:
    bool Has(const std::wstring& name) const { return values_.contains(name); }
    bool IsOn(const std::wstring& name, bool fallback = false) const;  // toggles
    std::wstring Text(const std::wstring& name, const std::wstring& fallback = {}) const;
    double Number(const std::wstring& name, double fallback) const;
    int Integer(const std::wstring& name, int fallback) const { return (int)Number(name, fallback); }

    void Set(const std::wstring& name, const std::wstring& value) { values_[name] = value; }
    void Erase(const std::wstring& name) { values_.erase(name); }
    const std::map<std::wstring, std::wstring>& Values() const { return values_; }
    std::vector<std::wstring> positional;

private:
    std::map<std::wstring, std::wstring> values_;
};

bool CheckValue(const OptionSpec& option, const std::wstring& value, std::string& error);
bool ParseOptions(std::span<const std::wstring> arguments, std::span<const OptionTable> tables, size_t maxPositional, Options& out, std::string& error);

// Quotes one argument the way CommandLineToArgvW and the C runtime read it back.
std::wstring QuoteArgument(const std::wstring& argument);
