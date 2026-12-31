#include "core/text.h"

#include <format>

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& text) {
    if (text.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring out(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), size);
    return out;
}

std::wstring Lower(std::wstring text) {
    CharLowerBuffW(text.data(), (DWORD)text.size());
    return text;
}

std::wstring Trim(const std::wstring& text) {
    const wchar_t* blanks = L" \t\r\n";
    size_t first = text.find_first_not_of(blanks);
    if (first == std::wstring::npos) return {};
    return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

bool ContainsNoCase(const std::wstring& text, const std::wstring& part) {
    return Lower(text).find(Lower(part)) != std::wstring::npos;
}

std::string HexCode(HRESULT hr) { return std::format("0x{:08X}", (unsigned)hr); }

std::wstring HandleText(HWND window) { return std::format(L"0x{:X}", (uintptr_t)window); }

std::wstring LastErrorText() { return std::wstring(winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError())).message()); }
