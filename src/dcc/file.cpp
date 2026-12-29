// SPDX-License-Identifier: MIT
#include "file.hpp"

#include <algorithm>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nx::dcc {

namespace fs = std::filesystem;

fs::path to_path(std::string_view utf8) { return fs::path{std::u8string{utf8.begin(), utf8.end()}}; }
std::string utf8(const fs::path& path) {
    const auto s = path.u8string();
    return {s.begin(), s.end()};
}

void remove_file(const fs::path& path) {
    std::error_code none;
    fs::remove(path, none);
}

#ifdef _WIN32

namespace {

using Kind = FileError::Kind;

HANDLE handle(std::intptr_t h) { return reinterpret_cast<HANDLE>(h); }

std::unexpected<FileError> failed(DWORD code = ::GetLastError()) {
    const auto kind = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION ? Kind::busy
                    : code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS       ? Kind::exists
                                                                                      : Kind::other;
    return std::unexpected(FileError{kind, std::system_category().message(static_cast<int>(code))});
}

OVERLAPPED place(std::uint64_t at) {
    OVERLAPPED o{};
    o.Offset = static_cast<DWORD>(at);
    o.OffsetHigh = static_cast<DWORD>(at >> 32);
    return o;
}

/// A HANDLE to a plain file: not a folder, a device like CON, or a link.
FileResult<std::intptr_t> open_handle(const fs::path& path, DWORD access, DWORD share, DWORD how, DWORD flags = 0) {
    const HANDLE h = ::CreateFileW(path.c_str(), access, share, nullptr, how, FILE_ATTRIBUTE_NORMAL | flags, nullptr);
    if (h == INVALID_HANDLE_VALUE) return failed();
    BY_HANDLE_FILE_INFORMATION is{};
    const bool plain = ::GetFileType(h) == FILE_TYPE_DISK && ::GetFileInformationByHandle(h, &is)
                    && !(is.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    && !((flags & FILE_FLAG_OPEN_REPARSE_POINT) && (is.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT));
    if (plain) return reinterpret_cast<std::intptr_t>(h);
    ::CloseHandle(h);
    return std::unexpected(FileError{Kind::not_a_file, "it isn't a file"});
}

}  // namespace

File::~File() {
    if (handle_ != none) ::CloseHandle(handle(handle_));
}

FileResult<File> File::open(const fs::path& path) {
    return open_handle(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING)
        .transform([](std::intptr_t h) { return File{h}; });
}
// Nobody may write to it: that's the lock. It can be renamed while it's open.
FileResult<File> File::open_part(const fs::path& path) {
    return open_handle(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT)
        .transform([](std::intptr_t h) { return File{h}; });
}
FileResult<File> File::create(const fs::path& path) {
    return open_handle(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, CREATE_NEW).transform([](std::intptr_t h) { return File{h}; });
}

FileResult<std::uint64_t> File::size() const {
    LARGE_INTEGER n{};
    if (!::GetFileSizeEx(handle(handle_), &n)) return failed();
    return static_cast<std::uint64_t>(n.QuadPart);
}
FileResult<std::size_t> File::read_at(std::span<char> into, std::uint64_t at) const {
    auto where = place(at);
    DWORD n = 0;
    if (!::ReadFile(handle(handle_), into.data(), static_cast<DWORD>(into.size()), &n, &where) && ::GetLastError() != ERROR_HANDLE_EOF) return failed();
    return n;
}
FileResult<> File::write_at(std::string_view bytes, std::uint64_t at) const {
    while (!bytes.empty()) {
        auto where = place(at);
        DWORD n = 0;
        if (!::WriteFile(handle(handle_), bytes.data(), static_cast<DWORD>(bytes.size()), &n, &where)) return failed();
        if (n == 0) return failed(ERROR_DISK_FULL);
        bytes.remove_prefix(n);
        at += n;
    }
    return {};
}
FileResult<> File::truncate(std::uint64_t size) const {
    FILE_END_OF_FILE_INFO end{};
    end.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
    if (!::SetFileInformationByHandle(handle(handle_), FileEndOfFileInfo, &end, sizeof end)) return failed();
    return {};
}
void File::permissions(int) const {}

FileResult<bool> take_name(const fs::path& from, const fs::path& to) {
    if (::MoveFileExW(from.c_str(), to.c_str(), 0)) return true;    // never over another
    if (::GetLastError() == ERROR_NOT_SAME_DEVICE) return false;
    return failed();
}

#else

namespace {

using Kind = FileError::Kind;

std::unexpected<FileError> failed(int code = errno) {
    const auto kind = code == EWOULDBLOCK || code == ETXTBSY ? Kind::busy : code == EEXIST ? Kind::exists : Kind::other;
    return std::unexpected(FileError{kind, std::generic_category().message(code)});
}
int fd(std::intptr_t h) { return static_cast<int>(h); }

}  // namespace

File::~File() {
    if (handle_ != none) ::close(fd(handle_));
}

FileResult<File> File::open(const fs::path& path) {
    // a pipe would keep us in open() for ever
    File f{::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK)};
    if (!f) return failed();
    if (auto n = f.size(); !n) return std::unexpected(n.error());
    return f;
}
FileResult<File> File::open_part(const fs::path& path) {
    File f{::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600)};
    if (!f || ::flock(fd(f.handle_), LOCK_EX | LOCK_NB) != 0) return failed();
    if (auto n = f.size(); !n) return std::unexpected(n.error());
    return f;
}
FileResult<File> File::create(const fs::path& path) {
    File f{::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)};
    if (!f) return failed();
    return f;
}

FileResult<std::uint64_t> File::size() const {
    struct stat s{};
    if (::fstat(fd(handle_), &s) != 0) return failed();
    if (!S_ISREG(s.st_mode)) return std::unexpected(FileError{Kind::not_a_file, "it isn't a file"});
    return static_cast<std::uint64_t>(s.st_size);
}
FileResult<std::size_t> File::read_at(std::span<char> into, std::uint64_t at) const {
    const auto n = ::pread(fd(handle_), into.data(), into.size(), static_cast<off_t>(at));
    if (n < 0) return failed();
    return static_cast<std::size_t>(n);
}
FileResult<> File::write_at(std::string_view bytes, std::uint64_t at) const {
    while (!bytes.empty()) {
        const auto n = ::pwrite(fd(handle_), bytes.data(), bytes.size(), static_cast<off_t>(at));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return failed(n < 0 ? errno : ENOSPC);
        bytes.remove_prefix(static_cast<std::size_t>(n));
        at += static_cast<std::uint64_t>(n);
    }
    return {};
}
FileResult<> File::truncate(std::uint64_t size) const {
    if (::ftruncate(fd(handle_), static_cast<off_t>(size)) != 0) return failed();
    return {};
}
void File::permissions(int mode) const { ::fchmod(fd(handle_), static_cast<mode_t>(mode & 0777)); }

FileResult<bool> take_name(const fs::path& from, const fs::path& to) {
    // an empty file of ours holds the name until the real one is there
    if (auto place = File::create(to); !place) return std::unexpected(place.error());
    if (::rename(from.c_str(), to.c_str()) == 0) return true;
    const int error = errno;
    ::unlink(to.c_str());
    if (error == EXDEV) return false;
    return failed(error);
}

#endif

}  // namespace nx::dcc
