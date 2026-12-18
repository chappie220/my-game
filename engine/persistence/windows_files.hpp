#pragma once

// Private Win32 storage for save slots and append-only journals.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace omg::winfile {
using Path = std::filesystem::path;

[[noreturn]] inline void fail(const char *operation, DWORD error = GetLastError()) {
    throw std::system_error(static_cast<int>(error), std::system_category(), operation);
}

class Handle {
    HANDLE value_;

  public:
    explicit Handle(HANDLE value) : value_(value) {
        if (!value || value == INVALID_HANDLE_VALUE)
            fail("open save handle");
    }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    ~Handle() {
        if (value_)
            CloseHandle(value_);
    }
    HANDLE get() const { return value_; }
    void close() {
        if (!CloseHandle(std::exchange(value_, nullptr)))
            fail("close save handle");
    }
};

inline BY_HANDLE_FILE_INFORMATION info(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION data{};
    if (!GetFileInformationByHandle(file, &data))
        fail("inspect save file");
    return data;
}

// A file lock cannot span replacement of both the primary and backup.
// Serialize cooperating readers and writers on the stable directory ID.
class DirectoryLock {
    static HANDLE mutexFor(const Path &path) {
        auto directory = path.has_parent_path() ? path.parent_path() : Path(L".");
        Handle folder(CreateFileW(directory.c_str(), FILE_READ_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        const auto data = info(folder.get());
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            fail("invalid save directory", ERROR_DIRECTORY);
        auto key = std::format(L"Global\\OMG-save-{}-{}-{}", data.dwVolumeSerialNumber,
                               data.nFileIndexHigh, data.nFileIndexLow);
        return CreateMutexW(nullptr, FALSE, key.c_str());
    }
    Handle mutex_;

  public:
    explicit DirectoryLock(const Path &path) : mutex_(mutexFor(path)) {
        const DWORD result = WaitForSingleObject(mutex_.get(), INFINITE);
        // After an abandoned lock the caller still validates both generations.
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
            fail("lock save directory");
    }
    ~DirectoryLock() { ReleaseMutex(mutex_.get()); }
};

inline void requireRegular(HANDLE file) {
    if (GetFileType(file) != FILE_TYPE_DISK ||
        (info(file).dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        fail("save must be a regular file", ERROR_INVALID_DATA);
}

inline void seek(HANDLE file, std::size_t offset) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN))
        fail("seek save file");
}

inline std::string contents(HANDLE file, std::size_t limit) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size))
        fail("measure save file");
    if (size.QuadPart < 0 || static_cast<std::uint64_t>(size.QuadPart) > limit)
        fail("save exceeds size limit", ERROR_FILE_TOO_LARGE);
    seek(file, 0);
    std::string bytes(static_cast<std::size_t>(size.QuadPart) + 1, '\0');
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        DWORD count{};
        if (!ReadFile(file, bytes.data() + pos, static_cast<DWORD>(bytes.size() - pos), &count, nullptr))
            fail("read save file");
        if (!count)
            break;
        pos += count;
    }
    if (pos + 1 != bytes.size())
        fail("save length changed", ERROR_INVALID_DATA);
    bytes.resize(pos);
    return bytes;
}

inline std::optional<std::string> read(const Path &path, std::size_t limit) {
    auto raw = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
        return {};
    Handle file(raw);
    requireRegular(file.get());
    return contents(file.get(), limit);
}

inline void writeAll(HANDLE file, std::string_view bytes) {
    while (!bytes.empty()) {
        DWORD n{};
        if (!WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr))
            fail("write save file");
        if (!n)
            fail("save write stalled", ERROR_WRITE_FAULT);
        bytes.remove_prefix(n);
    }
    if (!FlushFileBuffers(file))
        fail("flush save file");
}

// CREATE_NEW reserves the staging name. Only the final same-directory
// write-through rename may replace an existing generation.
template <typename Verify>
void publish(const Path &path, std::string_view bytes, bool replace, Verify verify) {
    Path temporary;
    HANDLE raw;
    unsigned attempt = 0;
    do {
        temporary = path.parent_path() /
                    std::format(L".omg-{}-{}-{}.tmp", GetCurrentProcessId(), GetCurrentThreadId(), attempt++);
        raw = CreateFileW(temporary.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                          CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    } while (raw == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS && attempt < 128);
    if (raw == INVALID_HANDLE_VALUE)
        fail("stage save file");
    struct Cleanup {
        const Path &path;
        bool published{};
        ~Cleanup() {
            if (!published)
                DeleteFileW(path.c_str());
        }
    } cleanup{temporary};
    Handle file(raw);
    writeAll(file.get(), bytes);
    verify(file.get());
    file.close();
    if (!MoveFileExW(temporary.c_str(), path.c_str(),
                     MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)))
        fail("publish save file");
    cleanup.published = true;
}

inline void publish(const Path &path, std::string_view bytes, bool replace = true) {
    publish(path, bytes, replace, [](HANDLE) {});
}

class Journal {
    Handle file_;

  public:
    Journal(const Path &path, bool write)
        : file_(CreateFileW(path.c_str(), write ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, write ? OPEN_ALWAYS : OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr)) {
        requireRegular(file_.get());
        OVERLAPPED offset{};
        if (!LockFileEx(file_.get(), write ? LOCKFILE_EXCLUSIVE_LOCK : 0, 0, MAXDWORD, MAXDWORD, &offset))
            fail("lock save journal");
    }
    std::string read(std::size_t limit) const { return contents(file_.get(), limit); }
    void append(std::size_t end, std::string_view bytes) {
        seek(file_.get(), end);
        if (!SetEndOfFile(file_.get()))
            fail("discard incomplete journal record");
        writeAll(file_.get(), bytes);
    }
};
} // namespace omg::winfile
