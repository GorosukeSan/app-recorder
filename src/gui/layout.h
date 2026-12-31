// Pure geometry of the main window. One unit is 1/15 of the font's line height, which is one pixel at 100% scale, so the
// layout follows the monitor scale and the text size of the system.
#pragma once
#include "core/win.h"

#include <map>

struct LayoutSize { double width, height; };
inline constexpr LayoutSize kDefaultSize{980, 660}, kMinimumSize{860, 540};  // client area without the status bar

std::map<int, RECT> LayoutMainWindow(SIZE client, double unit);
