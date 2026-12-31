#include "core/process.h"

#include <tlhelp32.h>

#include <algorithm>

std::wstring ProcessName(DWORD pid) {
    winrt::handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    std::wstring path(32768, L'\0');
    DWORD size = (DWORD)path.size();
    if (!process || !QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) return {};
    path.resize(size);
    return path.substr(path.find_last_of(L'\\') + 1);
}

uint64_t ProcessStartTime(DWORD pid) {
    winrt::handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!process || WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT || !GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) return 0;
    return (uint64_t)created.dwHighDateTime << 32 | created.dwLowDateTime;
}

bool IsSameProcessRunning(DWORD pid, uint64_t startTime) {
    uint64_t now = ProcessStartTime(pid);
    return now != 0 && now == startTime;
}

bool StartsOtherApps(const std::wstring& processName) { return _wcsicmp(processName.c_str(), L"explorer.exe") == 0; }

std::vector<DWORD> CollectTree(std::span<const DWORD> roots, std::span<const ProcessEntry> all, const std::function<uint64_t(DWORD)>& startTime) {
    std::vector<DWORD> tree;
    auto add = [&](DWORD pid) {
        if (pid != 0 && std::find(tree.begin(), tree.end(), pid) == tree.end()) tree.push_back(pid);
    };
    for (DWORD pid : roots) add(pid);
    for (size_t i = 0; i < tree.size(); ++i) {
        const DWORD parent = tree[i];
        auto entry = std::find_if(all.begin(), all.end(), [&](auto& e) { return e.pid == parent; });
        if (entry != all.end() && StartsOtherApps(entry->name)) continue;
        uint64_t parentStart = 0;
        for (auto& candidate : all) {
            if (candidate.parent != parent || candidate.pid == parent) continue;
            // Windows reuses process ids and keeps the id of a parent that has exited. A real child is never older
            // than its parent; without this check an unrelated application could join the recording.
            if (!parentStart) parentStart = startTime(parent);
            uint64_t childStart = startTime(candidate.pid);
            if (childStart && parentStart && childStart < parentStart) continue;
            add(candidate.pid);
        }
    }
    return tree;
}

std::vector<DWORD> ProcessTree(std::span<const DWORD> roots) {
    std::vector<ProcessEntry> all;
    if (winrt::file_handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)}) {
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot.get(), &entry); more; more = Process32NextW(snapshot.get(), &entry))
            all.push_back({entry.th32ProcessID, entry.th32ParentProcessID, entry.szExeFile});
    }
    return CollectTree(roots, all, ProcessStartTime);
}
