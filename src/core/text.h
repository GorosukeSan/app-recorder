#pragma once
#include "core/win.h"

#include <string>

std::string Utf8(const std::wstring& text);
std::wstring Wide(const std::string& text);
std::wstring Lower(std::wstring text);
std::wstring Trim(const std::wstring& text);
bool ContainsNoCase(const std::wstring& text, const std::wstring& part);  // an empty part is always contained
std::string HexCode(HRESULT hr);          // 0x80070057
std::wstring HandleText(HWND window);     // 0x1A2B3C
std::wstring LastErrorText();             // message of GetLastError()
