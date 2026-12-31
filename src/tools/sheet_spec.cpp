#include "tools/sheet_spec.h"

#include "core/text.h"
#include "core/values.h"

#include <algorithm>
#include <cmath>

namespace {
std::vector<std::wstring> SplitFilled(const std::wstring& text, wchar_t separator) {
    std::vector<std::wstring> parts;
    for (size_t from = 0; from <= text.size();) {
        size_t at = std::min(text.find(separator, from), text.size());
        if (std::wstring part = Trim(text.substr(from, at - from)); !part.empty()) parts.push_back(part);
        from = at + 1;
    }
    return parts;
}

bool ReadRange(const std::wstring& text, SheetSpec& spec) {
    if (text == L"all") {
        spec.from = 0;
        spec.to.reset();
        return true;
    }
    size_t dash = text.find(L'-');
    if (dash == std::wstring::npos) return false;
    std::wstring from = Trim(text.substr(0, dash)), to = Trim(text.substr(dash + 1));
    double start = 0, end = 0;
    if ((!from.empty() && !ReadNumber(from, start)) || (!to.empty() && !ReadNumber(to, end)) || start < 0 || end < 0) return false;
    spec.from = start;
    if (to.empty()) spec.to.reset();
    else spec.to = end;
    return true;
}
}  // namespace

bool SetSheetValue(SheetSpec& spec, const std::wstring& key, const std::wstring& input, std::string& error) {
    std::wstring value = Lower(Trim(input));
    double number = 0;
    bool isNumber = ReadNumber(value, number), isWhole = isNumber && number == std::floor(number);
    auto within = [&](double low, double high) { return isNumber && number >= low && number <= high; };
    auto pick = [&](SheetSpec::Pick how) { spec.pick = how; spec.amount = number; return true; };
    auto store = [&](int& field, int low, int high) { return isWhole && within(low, high) && ((field = (int)number), true); };

    bool ok = false;
    if (key == L"from") ok = within(0, 1e7) && ((spec.from = number), true);
    else if (key == L"to") ok = within(0, 1e7) && ((spec.to = number), true);
    else if (key == L"every") ok = isWhole && within(1, 1e6) && pick(SheetSpec::Pick::Every);
    else if (key == L"step") ok = within(0.001, 1e6) && pick(SheetSpec::Pick::Step);
    else if (key == L"count") ok = isWhole && within(1, 1e5) && pick(SheetSpec::Pick::Count);
    else if (key == L"cols") ok = store(spec.columns, 1, 1000);
    else if (key == L"rows") ok = value == L"auto" ? ((spec.rows = 0), true) : store(spec.rows, 0, 1000);
    else if (key == L"width") ok = store(spec.tileWidth, 16, 8192);
    else if (key == L"gap") ok = store(spec.gap, 0, 1000);
    else if (key == L"bg") ok = ReadColor(value, spec.background);
    else if (key == L"max-frames") ok = store(spec.maxFrames, 1, 100000);
    if (!ok) error = "bad contact sheet value: " + Utf8(key) + "=" + Utf8(input);
    return ok;
}

bool CheckSheetRange(const SheetSpec& spec, std::string& error) {
    if (!spec.to || *spec.to >= spec.from) return true;
    error = "contact sheet: the end of the range is before its start";
    return false;
}

bool ReadSheetSpec(const std::wstring& text, SheetSpec& spec, std::string& error) {
    bool first = true;
    for (auto& part : SplitFilled(Lower(text), L':')) {
        size_t equals = part.find(L'=');
        bool wasFirst = std::exchange(first, false);
        if (equals != std::wstring::npos) {
            if (!SetSheetValue(spec, Trim(part.substr(0, equals)), part.substr(equals + 1), error)) return false;
        } else if (part == L"nolabels") {
            spec.labels = false;
        } else if (!wasFirst || !ReadRange(part, spec)) {
            error = "bad contact sheet part: " + Utf8(part) + " (a range is FROM-TO in seconds, for example 2-3, 2-, -3 or all)";
            return false;
        }
    }
    return CheckSheetRange(spec, error);
}

bool ReadSheetSpecs(const std::wstring& text, std::vector<SheetSpec>& specs, std::string& error) {
    for (auto& part : SplitFilled(text, L';')) {
        SheetSpec spec;
        if (!ReadSheetSpec(part, spec, error)) return false;
        specs.push_back(spec);
    }
    return true;
}
