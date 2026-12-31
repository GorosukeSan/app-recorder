#pragma once
#include "core/win.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

std::wstring ProcessName(DWORD pid);        // empty when the process cannot be opened
uint64_t ProcessStartTime(DWORD pid);       // 0 when it is not running; tells a reused process id apart
bool IsSameProcessRunning(DWORD pid, uint64_t startTime);

// Explorer is the parent of every program started from the taskbar, the Start menu or the desktop, so its child
// processes are other applications and not parts of it.
bool StartsOtherApps(const std::wstring& processName);

struct ProcessEntry { DWORD pid, parent; std::wstring name; };
// The roots and their descendants, without the children of processes that start other applications.
std::vector<DWORD> CollectTree(std::span<const DWORD> roots, std::span<const ProcessEntry> all, const std::function<uint64_t(DWORD)>& startTime);
std::vector<DWORD> ProcessTree(std::span<const DWORD> roots);  // the same for the running processes
