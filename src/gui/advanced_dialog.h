#pragma once
#include "core/settings.h"
#include "core/win.h"

// Edits the rarely used options in settings. Returns false when it was cancelled.
bool ShowAdvancedDialog(HWND owner, Settings& settings);
