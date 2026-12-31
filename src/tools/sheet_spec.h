// What a contact sheet shows: "FROM-TO[:every=N|:step=S|:count=N][:cols=C][:rows=R|auto][:width=W][:gap=G][:bg=COLOR][:max-frames=N][:nolabels]".
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct SheetSpec {
    enum class Pick { Count, Every, Step };
    double from = 0;
    std::optional<double> to;     // seconds, inclusive; the end of the video when missing
    Pick pick = Pick::Count;
    double amount = 20;           // Count: frames spread over the range, Every: each Nth frame, Step: seconds between frames
    int columns = 5;
    int rows = 0;                 // 0 = as many as needed
    int tileWidth = 0;            // 0 = from the video
    int gap = 4;
    uint32_t background = 0x202020;
    bool labels = true;
    int maxFrames = 400;
};
inline constexpr wchar_t kDefaultSheetSpec[] = L"all:count=20:cols=5";

bool SetSheetValue(SheetSpec& spec, const std::wstring& key, const std::wstring& value, std::string& error);
bool CheckSheetRange(const SheetSpec& spec, std::string& error);
bool ReadSheetSpec(const std::wstring& text, SheetSpec& spec, std::string& error);
bool ReadSheetSpecs(const std::wstring& text, std::vector<SheetSpec>& specs, std::string& error);  // several, separated by ';'
