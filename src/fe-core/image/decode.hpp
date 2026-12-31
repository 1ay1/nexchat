// SPDX-License-Identifier: MIT
#pragma once
// decode.hpp: a picture someone linked to, as pixels: PNG, JPEG, GIF and WebP,
// moving ones too.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nx::media {

using Bytes = std::span<const std::uint8_t>;

struct Frame {
    std::vector<std::uint8_t> rgba;      ///< Picture::w x h
    int                       ms = 0;    ///< how long it shows
};
struct Picture {
    int                w = 0, h = 0;            ///< of the frames
    int                full_w = 0, full_h = 0;  ///< of the file
    const char*        kind = "";               ///< "GIF"
    std::vector<Frame> frames;                  ///< one: it doesn't move
};

struct Limits {
    int  w, h;                  ///< scaled down to fit in this, its shape kept
    bool grow = false;          ///< and up, if it's smaller
    bool moving = true;         ///< all its frames, not just the first
};

/// By what's in it, not what it's called. Nothing: it isn't a picture, or not
/// one that can be read here. Takes a while: call it from a task.
[[nodiscard]] std::optional<Picture> decode(Bytes file, const Limits& limits);

/// Fetch and decode in a task; `done` is called on the program's own thread:
/// the picture, or why there's none. The last few files are kept in memory, so
/// the same one again is quick, and its site isn't asked. (../../app/shell/image.cpp)
void fetch(const std::string& url, const Limits& limits, std::function<void(Picture, std::string trouble)> done);
/// The trouble was that it's a page, or a kind we can't read: a browser can.
[[nodiscard]] bool for_browser(std::string_view trouble);
/// Writes the file that was fetched to a path, as it came; false: it couldn't.
[[nodiscard]] std::function<bool(const std::string& path)> saver(const std::string& url);

}  // namespace nx::media
