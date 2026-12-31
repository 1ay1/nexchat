// SPDX-License-Identifier: MIT
// usage: image-tests tests/pictures
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "decode.h"
#include "decode.hpp"

using namespace nx::media;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}

/// 'r', 'g', 'b', '.' (nothing there), '?'
static char at(const Picture& p, std::size_t frame, int x, int y) {
    const auto* c = &p.frames[frame].rgba[static_cast<std::size_t>(y * p.w + x) * 4];
    if (c[3] < 128) return '.';
    if (c[0] > 200 && c[1] < 60 && c[2] < 60) return 'r';
    if (c[1] > 200 && c[0] < 60 && c[2] < 60) return 'g';
    if (c[2] > 200 && c[0] < 60 && c[1] < 60) return 'b';
    return '?';
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path dir = argv[1];
    const Limits all{.w = 100, .h = 100};

    // the blue goes over the red's left half
    const auto moving = decode(read(dir / "moving.gif"), all);
    CHECK(moving && moving->frames.size() == 2 && moving->w == 8 && moving->h == 4 && std::string_view{moving->kind} == "GIF");
    if (moving && moving->frames.size() == 2) {
        CHECK(at(*moving, 0, 0, 0) == 'r' && at(*moving, 0, 7, 3) == 'r');
        CHECK(at(*moving, 1, 0, 0) == 'b' && at(*moving, 1, 3, 3) == 'b' && at(*moving, 1, 4, 0) == 'r');
        CHECK(moving->frames[1].ms == 200);
    }
    const auto first = decode(read(dir / "moving.gif"), {.w = 100, .h = 100, .moving = false});
    CHECK(first && first->frames.size() == 1);
    const auto small = decode(read(dir / "moving.gif"), {.w = 4, .h = 100});
    CHECK(small && small->w == 4 && small->h == 2 && small->full_w == 8 && at(*small, 1, 0, 0) == 'b' && at(*small, 1, 3, 1) == 'r');

    // red at the top to blue at the bottom, whatever order its rows came in
    const auto rows = decode(read(dir / "interlaced.gif"), all);
    CHECK(rows && at(*rows, 0, 0, 0) == 'r' && at(*rows, 0, 15, 7) == 'b');
    for (int y = 1; rows && y < rows->h; ++y) {
        const auto blue = [&](int i) { return rows->frames[0].rgba[static_cast<std::size_t>(i * rows->w) * 4 + 2]; };
        CHECK(blue(y) >= blue(y - 1));
    }

    // only one that moves is kept small, for all its frames to fit
    for (const auto& [name, side] : {std::pair{"interlaced.gif", 2000}, std::pair{"moving.gif", 960}}) {
        auto wide = read(dir / name);
        wide[6] = 0xd0, wide[7] = 0x07;     // 2000 wide, it says
        const auto p = decode(wide, {.w = 4000, .h = 4000});
        CHECK(p && p->w == side && p->full_w == 2000);
    }

    // these are other libraries': none of them, no picture. 16x8, blue at the
    // left, and taken with the camera on its side
    if (const auto jpeg = decode(read(dir / "turned.jpg"), all)) {
        CHECK(jpeg->w == 8 && jpeg->h == 16 && at(*jpeg, 0, 4, 2) == 'b' && at(*jpeg, 0, 4, 13) == 'r');
    } else std::puts("JPEG: not here");
    if (const auto still = decode(read(dir / "still.webp"), all)) {
        CHECK(still->frames.size() == 1 && still->w == 8 && still->h == 4 && at(*still, 0, 4, 2) == 'g');
#ifndef __APPLE__       // which shows the first frame
        const auto webp = decode(read(dir / "moving.webp"), all);
        CHECK(webp && webp->frames.size() == 2 && at(*webp, 0, 0, 0) == 'g' && at(*webp, 1, 0, 0) == 'b' && webp->frames[1].ms == 200);
#endif
    } else std::puts("WebP: not here");

    int w = 0, h = 0;
    const auto gif = read(dir / "moving.gif");
    auto* rgb = nx_image_decode(gif.data(), gif.size(), 16, 16, &w, &h);     // the terminal's: as big as there's room
    CHECK(rgb && w == 16 && h == 8 && rgb[0] > 200 && rgb[2] < 60);
    std::free(rgb);

    // strangers' files: cut off anywhere, any byte another, any size claimed
    unsigned random = 1;
    for (const auto& e : std::filesystem::directory_iterator{dir}) {
        const auto good = read(e.path());
        for (std::size_t n = 0; n <= good.size(); ++n) (void)decode(Bytes{std::vector(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n))}, all);
        for (int i = 0; i < 3000; ++i) {
            auto bad = good;
            for (int k = 0; k < 1 + i % 4; ++k) {
                random = random * 1103515245 + 12345;
                bad[(random >> 8) % bad.size()] = static_cast<std::uint8_t>(random >> 24);
            }
            if (const auto p = decode(bad, all)) CHECK(p->w <= 100 && p->h <= 100 && !p->frames.empty() && p->frames[0].rgba.size() == static_cast<std::size_t>(p->w * p->h) * 4);
        }
    }
    auto huge = gif;
    huge[6] = huge[7] = huge[8] = huge[9] = 0xff;
    CHECK(!decode(huge, all));
    CHECK(!decode({}, all) && !decode(Bytes{reinterpret_cast<const std::uint8_t*>("just text"), 9}, all));
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
