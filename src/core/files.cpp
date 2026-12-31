#include "core/files.h"

#include "core/text.h"

#include <shlobj.h>

#include <format>

namespace {
std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) result = path;
    CoTaskMemFree(path);
    return result;
}

std::wstring HomeOverride() {
    DWORD size = GetEnvironmentVariableW(L"APP_RECORDER_HOME", nullptr, 0);
    if (size <= 1) return {};
    std::wstring home(size, L'\0');
    home.resize(GetEnvironmentVariableW(L"APP_RECORDER_HOME", home.data(), size));
    return FullPath(home);
}

std::wstring Created(std::wstring folder) {
    CreateFolders(folder);
    return folder;
}
}  // namespace

std::wstring ExePath() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), (DWORD)path.size()));
    return path;
}

std::wstring ExeFolder() {
    std::wstring path = ExePath();
    return path.substr(0, path.find_last_of(L'\\'));
}

std::wstring DataFolder() {
    std::wstring home = HomeOverride();
    return Created(home.empty() ? KnownFolder(FOLDERID_LocalAppData) + L"\\AppRecorderOpen" : home);
}

std::wstring SessionsFolder() { return Created(DataFolder() + L"\\sessions"); }

std::wstring DefaultOutputFolder(MediaFolder kind) {
    std::wstring home = HomeOverride();
    if (!home.empty()) return home;
    return KnownFolder(kind == MediaFolder::Videos ? FOLDERID_Videos : FOLDERID_Pictures) + L"\\AppRecorder";
}

std::wstring Timestamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return std::format(L"{:04}{:02}{:02}-{:02}{:02}{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

std::wstring FullPath(const std::wstring& path) {
    DWORD size = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!size) return path;
    std::wstring full(size, L'\0');
    full.resize(GetFullPathNameW(path.c_str(), size, full.data(), nullptr));
    return full;
}

std::wstring WithSuffix(const std::wstring& path, const std::wstring& suffix) {
    size_t dot = path.find_last_of(L'.'), slash = path.find_last_of(L"\\/");
    bool hasExtension = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash);
    return (hasExtension ? path.substr(0, dot) : path) + suffix;
}

bool PathExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

int64_t FileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return -1;
    return ((int64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}

void CreateFolders(const std::wstring& folder) { SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr); }

void CreateParentFolders(const std::wstring& file) {
    std::wstring full = FullPath(file);
    CreateFolders(full.substr(0, full.find_last_of(L'\\')));
}

bool MoveReplacing(const std::wstring& from, const std::wstring& to) {
    for (int i = 0; i < 20; ++i) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(10);
    }
    return false;
}

std::optional<FileIdentity> IdentityOf(const std::wstring& path) {
    winrt::file_handle file(CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    BY_HANDLE_FILE_INFORMATION info;
    if (!file || !GetFileInformationByHandle(file.get(), &info)) return std::nullopt;
    auto join = [](DWORD high, DWORD low) { return ((uint64_t)high << 32) | low; };
    return FileIdentity{info.dwVolumeSerialNumber, join(info.nFileIndexHigh, info.nFileIndexLow), join(info.nFileSizeHigh, info.nFileSizeLow),
                        join(info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime)};
}

bool SameFile(const std::wstring& a, const std::wstring& b) {
    if (Lower(FullPath(a)) == Lower(FullPath(b))) return true;
    auto first = IdentityOf(a), second = IdentityOf(b);
    return first && second && first->volume == second->volume && first->file == second->file;
}

bool TemporaryFile::Create(const std::wstring& target, const std::wstring& extension) {
    Delete();
    const std::wstring stem = WithSuffix(target, L"." + std::to_wstring(GetCurrentProcessId()));
    for (int i = 1; i < 1000; ++i) {
        path_ = stem + (i > 1 ? L"-" + std::to_wstring(i) : L"") + L".partial" + extension;
        winrt::file_handle file(CreateFileW(path_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (file) return owned_ = true;
        if (GetLastError() != ERROR_FILE_EXISTS) break;
    }
    path_.clear();
    return false;
}

void TemporaryFile::Delete() {
    if (!owned_) return;
    DeleteFileW(path_.c_str());
    path_.clear();
    owned_ = false;
}

bool TemporaryFile::MoveTo(const std::wstring& target) {
    if (!MoveReplacing(path_, target)) return false;
    owned_ = false;
    return true;
}

std::wstring TemporaryFile::MoveBeside(const std::wstring& target) {
    const std::wstring stem = WithSuffix(target, L""), extension = target.substr(stem.size());
    std::wstring name = target;
    for (int i = 2, busy = 0; i < 1000 && busy < 20;) {
        if (MoveFileExW(path_.c_str(), name.c_str(), 0)) {
            owned_ = false;
            return name;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS || GetLastError() == ERROR_FILE_EXISTS) {
            name = stem + L"-" + std::to_wstring(i++) + extension;
        } else {  // for example a virus scanner that reads the new file
            ++busy;
            Sleep(10);
        }
    }
    return {};
}

bool HasPartial(const std::wstring& target, const std::wstring& extension) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((WithSuffix(target, L".*.partial") + extension).c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return false;
    FindClose(search);
    return true;
}

bool WriteTextFile(const std::wstring& path, const std::string& text) {
    // The process id keeps two writers (for example the GUI and the CLI) from sharing one temporary file.
    std::wstring temporary = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    bool written = false;
    {
        winrt::file_handle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!file) return false;
        DWORD size = 0;
        written = WriteFile(file.get(), text.data(), (DWORD)text.size(), &size, nullptr) && size == text.size();
    }
    if (written && MoveReplacing(temporary, path)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}

std::optional<std::string> ReadTextFile(const std::wstring& path) {
    winrt::file_handle file;
    for (int i = 0; !file && i < 20; ++i) {
        if (i) Sleep(10);  // the file cannot be opened for a moment while another process replaces it
        file.attach(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!file && GetLastError() != ERROR_ACCESS_DENIED && GetLastError() != ERROR_SHARING_VIOLATION) return std::nullopt;
    }
    LARGE_INTEGER size{};
    if (!file || !GetFileSizeEx(file.get(), &size)) return std::nullopt;
    std::string text((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    if (!ReadFile(file.get(), text.data(), (DWORD)text.size(), &read, nullptr)) return std::nullopt;
    text.resize(read);
    return text;
}
