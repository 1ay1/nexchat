// SPDX-License-Identifier: MIT
#pragma once
// nx::dcc::File: the files of a transfer, as little of them as wire.cpp needs.
// Paths are UTF-8, on Windows too.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace nx::dcc {

/// Why not. `busy`: someone has it open; `exists`: there's one of that name.
struct FileError {
    enum class Kind : std::uint8_t { other, busy, exists, not_a_file } kind = Kind::other;
    std::string text;
};
template <class T = void> using FileResult = std::expected<T, FileError>;

[[nodiscard]] std::filesystem::path to_path(std::string_view utf8);
[[nodiscard]] std::string utf8(const std::filesystem::path& path);

/// An open file, closed when it goes.
class File {
public:
    File() = default;
    File(File&& o) noexcept : handle_(std::exchange(o.handle_, none)) {}
    File& operator=(File&& o) noexcept {
        std::swap(handle_, o.handle_);
        return *this;
    }
    ~File();

    /// One to send. Never waits, whatever it is.
    [[nodiscard]] static FileResult<File> open(const std::filesystem::path& path);
    /// One to go on with, made if there's none, and nobody else's while it's
    /// open. A link isn't followed.
    [[nodiscard]] static FileResult<File> open_part(const std::filesystem::path& path);
    /// A new one, and never one that's there.
    [[nodiscard]] static FileResult<File> create(const std::filesystem::path& path);

    [[nodiscard]] FileResult<std::uint64_t> size() const;
    /// 0: that's the end.
    [[nodiscard]] FileResult<std::size_t> read_at(std::span<char> into, std::uint64_t at) const;
    [[nodiscard]] FileResult<> write_at(std::string_view bytes, std::uint64_t at) const;
    [[nodiscard]] FileResult<> truncate(std::uint64_t size) const;
    /// As in chmod. Windows has nothing like it: a file is as its folder says.
    void permissions(int mode) const;

    explicit operator bool() const noexcept { return handle_ != none; }

private:
    static constexpr std::intptr_t none = -1;       ///< a descriptor, or a HANDLE
    explicit File(std::intptr_t handle) noexcept : handle_(handle) {}
    std::intptr_t handle_ = none;
};

/// `from` gets the name `to`, which nothing has. False: they aren't on one disk.
[[nodiscard]] FileResult<bool> take_name(const std::filesystem::path& from, const std::filesystem::path& to);
void remove_file(const std::filesystem::path& path);

}  // namespace nx::dcc
