#include "core/values.h"

#include "core/text.h"

#include <cmath>
#include <cwchar>
#include <format>
#include <map>

namespace {
std::vector<std::wstring> Split(const std::wstring& text, wchar_t separator) {
    std::vector<std::wstring> parts;
    size_t from = 0;
    for (size_t at; (at = text.find(separator, from)) != std::wstring::npos; from = at + 1) parts.push_back(Trim(text.substr(from, at - from)));
    parts.push_back(Trim(text.substr(from)));
    return parts;
}

bool ReadIntegers(const std::wstring& text, wchar_t separator, size_t count, std::vector<int64_t>& values) {
    values.clear();
    for (auto& part : Split(text, separator)) {
        int64_t value = 0;
        if (!ReadInteger(part, value)) return false;
        values.push_back(value);
    }
    return values.size() == count;
}
}  // namespace

bool ReadNumber(const std::wstring& text, double& value) {
    if (text.empty() || iswspace(text[0])) return false;
    wchar_t* end = nullptr;
    value = std::wcstod(text.c_str(), &end);
    return *end == L'\0' && std::isfinite(value);
}

bool ReadInteger(const std::wstring& text, int64_t& value) {
    double number = 0;
    if (!ReadNumber(text, number) || number != std::floor(number) || std::fabs(number) > 1e15) return false;
    value = (int64_t)number;
    return true;
}

bool ReadColor(const std::wstring& input, uint32_t& rgb) {
    static const std::map<std::wstring, uint32_t> names = {
        {L"black", 0x000000}, {L"white", 0xFFFFFF}, {L"gray", 0x808080}, {L"green", 0x00FF00},
        {L"magenta", 0xFF00FF}, {L"blue", 0x0000FF}, {L"red", 0xFF0000}};
    std::wstring text = Lower(Trim(input));
    if (auto name = names.find(text); name != names.end()) { rgb = name->second; return true; }
    std::vector<int64_t> parts;
    if (ReadIntegers(text, L',', 3, parts)) {
        for (int64_t part : parts)
            if (part < 0 || part > 255) return false;
        rgb = (uint32_t)(parts[0] << 16 | parts[1] << 8 | parts[2]);
        return true;
    }
    if (text.starts_with(L"#")) text.erase(0, 1);
    else if (text.starts_with(L"0x")) text.erase(0, 2);
    if (text.size() != 6 || text.find_first_not_of(L"0123456789abcdef") != std::wstring::npos) return false;
    rgb = std::wcstoul(text.c_str(), nullptr, 16);
    return true;
}

bool ReadSize(const std::wstring& text, SIZE& size) {
    std::vector<int64_t> parts;
    if (!ReadIntegers(Lower(text), L'x', 2, parts)) return false;
    for (int64_t part : parts)
        if (part < 16 || part > kMaxCanvasSide) return false;
    const SIZE read{(LONG)parts[0], (LONG)parts[1]};
    if (!FitsEncoder(read)) return false;
    size = read;
    return true;
}

bool ReadRect(const std::wstring& text, RECT& rect) {
    std::vector<int64_t> parts;
    if (!ReadIntegers(text, L',', 4, parts)) return false;
    for (int64_t part : parts)
        if (part < 0 || part > 32767) return false;
    if (parts[2] == 0 || parts[3] == 0) return false;
    rect = {(LONG)parts[0], (LONG)parts[1], (LONG)(parts[0] + parts[2]), (LONG)(parts[1] + parts[3])};
    return true;
}

bool ReadIds(const std::wstring& text, std::vector<DWORD>& ids) {
    ids.clear();
    for (auto& part : Split(text, L',')) {
        int64_t id = 0;
        if (!ReadInteger(part, id) || id <= 0 || id > MAXDWORD) return false;
        ids.push_back((DWORD)id);
    }
    return true;
}

std::wstring ColorText(uint32_t rgb) { return std::format(L"#{:06X}", rgb & 0xFFFFFF); }
