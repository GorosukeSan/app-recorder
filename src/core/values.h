// Strict readers for option values. All of them return false instead of guessing.
#pragma once
#include "core/win.h"

#include <cstdint>
#include <string>
#include <vector>

bool ReadNumber(const std::wstring& text, double& value);
bool ReadInteger(const std::wstring& text, int64_t& value);
bool ReadColor(const std::wstring& text, uint32_t& rgb);  // #RRGGBB, r,g,b or a color name -> 0xRRGGBB
// H.264 encoders accept neither wider pictures nor more blocks of 16x16 pixels than 4096x2304 has (level 5.2).
inline constexpr int kMaxCanvasSide = 4096;
constexpr bool FitsEncoder(SIZE size) {
    return size.cx <= kMaxCanvasSide && size.cy <= kMaxCanvasSide && (int64_t)((size.cx + 15) / 16) * ((size.cy + 15) / 16) <= 256 * 144;
}
bool ReadSize(const std::wstring& text, SIZE& size);      // 1920x1080, a canvas that fits the encoder
bool ReadRect(const std::wstring& text, RECT& rect);      // x,y,w,h
bool ReadIds(const std::wstring& text, std::vector<DWORD>& ids);  // 123,456
std::wstring ColorText(uint32_t rgb);                     // #RRGGBB
