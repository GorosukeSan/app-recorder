#pragma once
#include <cstdint>
#include <optional>
#include <string>

std::wstring ExePath();
std::wstring ExeFolder();

// APP_RECORDER_HOME moves settings, sessions and the default output folders into one folder (used by the tests).
std::wstring DataFolder();      // %LOCALAPPDATA%\AppRecorderOpen
std::wstring SessionsFolder();  // <data folder>\sessions
enum class MediaFolder { Videos, Pictures };
std::wstring DefaultOutputFolder(MediaFolder kind);  // %USERPROFILE%\Videos\AppRecorder

std::wstring Timestamp();  // 20260131-235959
std::wstring FullPath(const std::wstring& path);
std::wstring WithSuffix(const std::wstring& path, const std::wstring& suffix);  // a\b.mp4 + ".small.mp4" -> a\b.small.mp4
bool PathExists(const std::wstring& path);
int64_t FileSize(const std::wstring& path);  // -1 when missing
void CreateFolders(const std::wstring& folder);
void CreateParentFolders(const std::wstring& file);

// Tells whether a path still names the same, unchanged file.
struct FileIdentity {
    uint32_t volume = 0;
    uint64_t file = 0, size = 0, written = 0;
    bool operator==(const FileIdentity&) const = default;
};
std::optional<FileIdentity> IdentityOf(const std::wstring& path);
bool SameFile(const std::wstring& a, const std::wstring& b);  // also for short names, links and other spellings of one path

// A new file next to its target, under a name that no other file has: a\b.mp4 -> a\b.PID.partial.mp4.
// It is deleted at the end unless it was moved or kept, and only when this object created it.
class TemporaryFile {
public:
    TemporaryFile() = default;
    ~TemporaryFile() { Delete(); }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    bool Create(const std::wstring& target, const std::wstring& extension);
    bool MoveTo(const std::wstring& target);                       // replaces an older file
    std::wstring MoveBeside(const std::wstring& target);           // to the target or, when that exists, to a\b-2.mp4 and so on; empty on failure
    void Keep() { owned_ = false; }
    void Delete();
    const std::wstring& Path() const { return path_; }

private:
    std::wstring path_;
    bool owned_ = false;
};
bool HasPartial(const std::wstring& target, const std::wstring& extension);  // someone is writing it, or was interrupted

bool MoveReplacing(const std::wstring& from, const std::wstring& to);  // waits a moment for a reader of the old file
bool WriteTextFile(const std::wstring& path, const std::string& text);  // replaces the file in one step
std::optional<std::string> ReadTextFile(const std::wstring& path);
