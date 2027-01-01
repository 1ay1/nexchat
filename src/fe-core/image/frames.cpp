// SPDX-License-Identifier: MIT
// frames.cpp: every kind of picture. GIF is read here. JPEG and WebP are the
// system's libraries', if it has them (nearly every desktop does): opened when
// one is first needed, so that nexchat runs without. macOS reads all but GIF
// by itself (decode.cpp).
//
// The files are strangers': what one says about itself is checked before
// memory is taken for it, and there's an end to the work it can make.

#include "decode.hpp"

#include "decode.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <utility>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <dlfcn.h>
#define NX_SYSTEM_CODECS
#endif

/// decode.cpp's: one still picture as RGB over grey, scaled up or down to the box.
unsigned char* nx_image_still(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h);

namespace nx::media {
namespace {

constexpr std::int64_t max_pixels = 36'000'000;          // a small file can claim any size; an 8K screen is 33
constexpr std::int64_t max_work = 400'000'000;           // pixels gone over for all of a moving one's frames
constexpr std::size_t  max_kept = 256u * 1024 * 1024;    // bytes of frames
constexpr int          max_moving = 960;                 // a side of one that moves: every frame is kept

struct Size { int w = 0, h = 0; };

bool fine(std::int64_t w, std::int64_t h) { return w > 0 && h > 0 && w <= max_pixels / h; }

std::uint32_t le(Bytes b, std::size_t at, int bytes) {
    std::uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= std::uint32_t{at + static_cast<std::size_t>(i) < b.size() ? b[at + static_cast<std::size_t>(i)] : std::uint8_t{0}} << (8 * i);
    return v;
}
std::uint32_t be(Bytes b, std::size_t at, int bytes) {
    std::uint32_t v = 0;
    for (int i = 0; i < bytes; ++i) v = v << 8 | (at + static_cast<std::size_t>(i) < b.size() ? b[at + static_cast<std::size_t>(i)] : 0u);
    return v;
}
bool has(Bytes b, std::size_t at, std::string_view s) { return b.size() >= at + s.size() && std::memcmp(b.data() + at, s.data(), s.size()) == 0; }

Size box_for(Size full, const Limits& l) {
    double k = std::min(static_cast<double>(l.w) / full.w, static_cast<double>(l.h) / full.h);
    if (!l.grow) k = std::min(k, 1.0);
    return {std::clamp(static_cast<int>(full.w * k), 1, std::max(l.w, 1)), std::clamp(static_cast<int>(full.h * k), 1, std::max(l.h, 1))};
}

/// Each pixel is the average of the ones it stands for; what can't be seen of
/// them doesn't colour it.
std::vector<std::uint8_t> scaled(const std::uint8_t* from, Size a, Size b) {
    if (a.w == b.w && a.h == b.h) return {from, from + static_cast<std::ptrdiff_t>(a.w) * a.h * 4};
    std::vector<std::uint8_t> out(static_cast<std::size_t>(b.w) * static_cast<std::size_t>(b.h) * 4);
    auto* o = out.data();
    for (int y = 0; y < b.h; ++y) {
        const std::int64_t y0 = std::int64_t{y} * a.h / b.h, y1 = std::max(y0 + 1, std::int64_t{y + 1} * a.h / b.h);
        for (int x = 0; x < b.w; ++x, o += 4) {
            const std::int64_t x0 = std::int64_t{x} * a.w / b.w, x1 = std::max(x0 + 1, std::int64_t{x + 1} * a.w / b.w);
            std::uint64_t c[3] = {}, alpha = 0;
            for (std::int64_t sy = y0; sy < y1; ++sy)
                for (const auto *p = from + (sy * a.w + x0) * 4, *end = p + (x1 - x0) * 4; p < end; p += 4) {
                    for (int i = 0; i < 3; ++i) c[i] += std::uint64_t{p[i]} * p[3];
                    alpha += p[3];
                }
            for (int i = 0; i < 3; ++i) o[i] = alpha ? static_cast<std::uint8_t>(c[i] / alpha) : std::uint8_t{0};
            o[3] = static_cast<std::uint8_t>(alpha / static_cast<std::uint64_t>((y1 - y0) * (x1 - x0)));
        }
    }
    return out;
}

/// Frames as they come, until there are enough.
struct Film {
    Picture       picture;
    Limits        limits;
    std::int64_t  work = 0;

    Film(const char* kind, Size full, Limits l) : limits(l) {
        const auto size = box_for(full, limits);
        picture = {size.w, size.h, full.w, full.h, kind, {}};
    }
    /// False: no more.
    bool add(const std::uint8_t* rgba, int ms) {
        const Size full{picture.full_w, picture.full_h}, size{picture.w, picture.h};
        // browsers show the ones that ask for no time at all for a tenth of a second
        picture.frames.push_back({scaled(rgba, full, size), ms <= 10 ? 100 : ms});
        work += std::int64_t{full.w} * full.h;
        const std::size_t each = static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4;
        return limits.moving && work < max_work && (picture.frames.size() + 1) * each <= max_kept;
    }
    std::optional<Picture> done() { return picture.frames.empty() ? std::nullopt : std::optional{std::move(picture)}; }
};

Limits for_moving(Limits l) {
    if (l.moving) l.w = std::min(l.w, max_moving), l.h = std::min(l.h, max_moving);
    return l;
}

// ── GIF ─────────────────────────────────────────────────────────────────

/// A GIF's data comes in blocks of up to 255 bytes, each after its length.
struct Blocks {
    Bytes         in;
    std::size_t&  at;
    std::size_t   left = 0;
    std::uint32_t bits = 0;
    int           have = 0;
    bool          over = false;

    int code(int size) {
        while (have < size) {
            if (left == 0) {
                left = over || at >= in.size() ? 0 : in[at++];
                if (left == 0) return over = true, -1;
            }
            if (at >= in.size()) return over = true, left = 0, -1;
            bits |= std::uint32_t{in[at++]} << have;
            have += 8, --left;
        }
        const int c = static_cast<int>(bits & ((1u << size) - 1));
        bits >>= size, have -= size;
        return c;
    }
    /// To what's after them.
    void skip() {
        if (over) return;
        at += left;
        while (at < in.size() && in[at] != 0) at += in[at] + std::size_t{1};
        ++at;
    }
};

/// What's missing of a file that was cut off is colour 0.
std::vector<std::uint8_t> unpack(Bytes in, std::size_t& at, std::size_t count) {
    std::vector<std::uint8_t> out(count);
    const int first_size = at < in.size() ? in[at++] : 0;
    Blocks blocks{in, at};
    if (first_size < 1 || first_size > 8) return blocks.skip(), std::vector<std::uint8_t>{};
    const int clear = 1 << first_size, end = clear + 1;
    std::array<std::uint16_t, 4096> before{};
    std::array<std::uint8_t, 4096>  last{};
    std::array<std::uint8_t, 4098>  word;
    int next = end + 1, size = first_size + 1, previous = -1;
    std::uint8_t first = 0;
    for (std::size_t n = 0; n < count;) {
        const int code = blocks.code(size);
        if (code < 0 || code == end) break;
        if (code == clear) {
            next = end + 1, size = first_size + 1, previous = -1;
            continue;
        }
        std::size_t length = 0;
        int c = code;
        if (previous < 0) {
            if (code > clear) break;
        } else if (code >= next) {
            if (code > next) break;
            word[length++] = first;     // the word being made: the one before, and its own first
            c = previous;
        }
        while (c > end) word[length++] = last[static_cast<std::size_t>(c)], c = before[static_cast<std::size_t>(c)];
        word[length++] = first = static_cast<std::uint8_t>(c);
        while (length > 0 && n < count) out[n++] = word[--length];
        if (previous >= 0 && next < 4096) {
            before[static_cast<std::size_t>(next)] = static_cast<std::uint16_t>(previous);
            last[static_cast<std::size_t>(next)] = first;
            if (++next == 1 << size && size < 12) ++size;
        }
        previous = code;
    }
    blocks.skip();
    return out;
}

/// It has a second frame.
bool moves(Bytes in, std::size_t at) {
    const auto table = [&](std::size_t flags_at) { return flags_at < in.size() && in[flags_at] & 0x80 ? std::size_t{3} << ((in[flags_at] & 7) + 1) : 0; };
    for (int frames = 0; at < in.size();) {
        const auto what = in[at++];
        if (what == 0x21) ++at;
        else if (what != 0x2c || ++frames == 2) return frames == 2;
        else at += 9 + table(at + 8) + 1;
        Blocks{in, at}.skip();
    }
    return false;
}

std::optional<Picture> gif(Bytes in, const Limits& limits) {
    const Size full{static_cast<int>(le(in, 6, 2)), static_cast<int>(le(in, 8, 2))};
    if (in.size() < 13 || !fine(full.w, full.h)) return {};
    std::size_t at = 13;
    const auto colours = [&](std::uint8_t flags) {
        const Bytes table = flags & 0x80 && at < in.size() ? in.subspan(at, std::min(in.size() - at, std::size_t{3} << ((flags & 7) + 1))) : Bytes{};
        at += table.size();
        return table;
    };
    const Bytes shared = colours(in[10]);
    Film film{"GIF", full, moves(in, at) ? for_moving(limits) : limits};
    std::vector<std::uint8_t> canvas(static_cast<std::size_t>(full.w) * static_cast<std::size_t>(full.h) * 4), kept;
    int ms = 0, through = -1, after = 0;
    while (at < in.size()) {
        const auto what = in[at++];
        if (what == 0x21) {
            const auto label = at < in.size() ? in[at++] : std::uint8_t{0};
            if (label == 0xf9 && at + 5 <= in.size() && in[at] == 4) {
                after = in[at + 1] >> 2 & 7;
                ms = static_cast<int>(le(in, at + 2, 2)) * 10;
                through = in[at + 1] & 1 ? in[at + 4] : -1;
            }
            Blocks{in, at}.skip();
            continue;
        }
        if (what != 0x2c || at + 9 > in.size()) break;
        const int x = static_cast<int>(le(in, at, 2)), y = static_cast<int>(le(in, at + 2, 2));
        const int w = static_cast<int>(le(in, at + 4, 2)), h = static_cast<int>(le(in, at + 6, 2));
        const auto flags = in[at + 8];
        at += 9;
        auto table = colours(flags);
        if (table.empty()) table = shared;
        if (w > 0 && h > 0 && !fine(w, h)) break;
        film.work += std::int64_t{w} * h;
        const auto pixels = unpack(in, at, static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
        if (after == 3) kept = canvas;
        if (!pixels.empty()) {
            static constexpr int start[] = {0, 4, 2, 1}, step[] = {8, 8, 4, 2};
            int row = 0, pass = 0;
            for (int i = 0; i < h; ++i) {
                if (y + row < full.h)
                    for (int j = 0; j < std::min(w, full.w - x); ++j) {
                        const std::size_t c = pixels[static_cast<std::size_t>(i) * static_cast<std::size_t>(w) + static_cast<std::size_t>(j)];
                        if (static_cast<int>(c) == through || c * 3 + 3 > table.size()) continue;
                        auto* p = &canvas[(static_cast<std::size_t>(y + row) * static_cast<std::size_t>(full.w) + static_cast<std::size_t>(x + j)) * 4];
                        std::copy_n(&table[c * 3], 3, p);
                        p[3] = 255;
                    }
                if (!(flags & 0x40)) { ++row; continue; }
                for (row += step[pass]; row >= h && pass < 3;) row = start[++pass];     // every 8th row, then those between
            }
        }
        if (!film.add(canvas.data(), ms)) break;
        if (after == 3) canvas = std::move(kept);
        if (after == 2)
            for (int i = y; i < std::min(y + h, full.h); ++i)
                if (x < full.w) std::fill_n(&canvas[(static_cast<std::size_t>(i) * static_cast<std::size_t>(full.w) + static_cast<std::size_t>(x)) * 4], static_cast<std::size_t>(std::min(w, full.w - x)) * 4, std::uint8_t{0});
        ms = 0, through = -1, after = 0;
    }
    return film.done();
}

// ── JPEG, WebP ──────────────────────────────────────────────────────────

Size size_of_jpeg(Bytes in) {
    for (std::size_t at = 2; at + 9 < in.size() && in[at] == 0xff;) {
        const auto mark = in[at + 1];
        if (mark == 0xff) { ++at; continue; }
        if (mark >= 0xc0 && mark <= 0xcf && mark != 0xc4 && mark != 0xc8 && mark != 0xcc) return {static_cast<int>(be(in, at + 7, 2)), static_cast<int>(be(in, at + 5, 2))};
        at += 2 + be(in, at + 2, 2);
    }
    return {};
}

Size size_of_webp(Bytes in) {
    if (has(in, 12, "VP8X")) return {static_cast<int>(le(in, 24, 3)) + 1, static_cast<int>(le(in, 27, 3)) + 1};
    if (has(in, 12, "VP8L")) { const auto v = le(in, 21, 4); return {static_cast<int>(v & 0x3fff) + 1, static_cast<int>(v >> 14 & 0x3fff) + 1}; }
    if (has(in, 12, "VP8 ")) return {static_cast<int>(le(in, 26, 2) & 0x3fff), static_cast<int>(le(in, 28, 2) & 0x3fff)};
    return {};
}

/// How the camera was held (EXIF): 1 as it is, 3 on its head, 6 and 8 on a side…
int turned(Bytes in) {
    for (std::size_t at = 2; at + 4 < in.size() && in[at] == 0xff && in[at + 1] != 0xda;) {
        const std::size_t length = be(in, at + 2, 2);
        if (in[at + 1] == 0xe1 && has(in, at + 4, std::string_view{"Exif\0\0", 6}) && at + 2 + length <= in.size() && length >= 16) {
            const auto tiff = in.subspan(at + 10, length - 8);
            const bool little = has(tiff, 0, "II");
            const auto number = [&](std::size_t i, int bytes) { return std::size_t{little ? le(tiff, i, bytes) : be(tiff, i, bytes)}; };
            const auto list = number(4, 4);
            if (list + 2 > tiff.size()) return 1;
            for (std::size_t i = 0, n = number(list, 2); i < n && list + 14 + i * 12 <= tiff.size(); ++i)
                if (number(list + 2 + i * 12, 2) == 0x0112) {
                    const auto way = static_cast<int>(number(list + 10 + i * 12, 2));
                    return way >= 1 && way <= 8 ? way : 1;
                }
            return 1;
        }
        at += 2 + length;
    }
    return 1;
}

std::vector<std::uint8_t> upright(const std::vector<std::uint8_t>& in, Size& s, int way) {
    if (way == 1) return in;
    const Size to = way >= 5 ? Size{s.h, s.w} : s;
    std::vector<std::uint8_t> out(in.size());
    for (int y = 0; y < to.h; ++y)
        for (int x = 0; x < to.w; ++x) {
            int fx = way >= 5 ? y : x, fy = way >= 5 ? x : y;
            if (way == 2 || way == 3 || way == 7 || way == 8) fx = s.w - 1 - fx;
            if (way == 3 || way == 4 || way == 6 || way == 7) fy = s.h - 1 - fy;
            std::copy_n(&in[(static_cast<std::size_t>(fy) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(fx)) * 4], 4,
                        &out[(static_cast<std::size_t>(y) * static_cast<std::size_t>(to.w) + static_cast<std::size_t>(x)) * 4]);
        }
    s = to;
    return out;
}

#ifdef NX_SYSTEM_CODECS

template <class F> bool find(void* library, const char* name, F*& f) {
    f = library ? reinterpret_cast<F*>(::dlsym(library, name)) : nullptr;
    return f != nullptr;
}

/// libjpeg-turbo's TurboJPEG API, as it is since 2.0.
struct Turbo {
    struct Part { int num, denom; };
    void* (*start)();
    int (*header)(void*, const unsigned char*, unsigned long, int*, int*, int*, int*);
    int (*decompress)(void*, const unsigned char*, unsigned long, unsigned char*, int, int, int, int, int);
    Part* (*parts)(int*);
    int (*error)(void*);
    int (*end)(void*);
    bool there = false;
    Turbo() {
        void* l = ::dlopen("libturbojpeg.so.0", RTLD_NOW | RTLD_LOCAL);
        there = find(l, "tjInitDecompress", start) && find(l, "tjDecompressHeader3", header) && find(l, "tjDecompress2", decompress) &&
                find(l, "tjGetScalingFactors", parts) && find(l, "tjGetErrorCode", error) && find(l, "tjDestroy", end);
    }
};

std::optional<Picture> jpeg(Bytes in, const Limits& limits) {
    static const Turbo turbo;
    if (!turbo.there) return {};
    const std::unique_ptr<void, int (*)(void*)> jpeg{turbo.start(), turbo.end};
    Size full;
    int sampling = 0, colours = 0;
    if (!jpeg || turbo.header(jpeg.get(), in.data(), static_cast<unsigned long>(in.size()), &full.w, &full.h, &sampling, &colours) != 0 || !fine(full.w, full.h)) return {};
    const int way = turned(in);
    const Size stands = way >= 5 ? Size{full.h, full.w} : full, to = box_for(stands, limits), lies = way >= 5 ? Size{to.h, to.w} : to;
    // it can be read at a half, a quarter… of its size: the smallest that's enough
    Size read = full;
    int n = 0;
    if (const auto* part = turbo.parts(&n))
        for (int i = 0; i < n; ++i) {
            const auto of = [&](int side) { return static_cast<int>((std::int64_t{side} * part[i].num + part[i].denom - 1) / part[i].denom); };
            if (of(full.w) >= lies.w && of(full.h) >= lies.h && of(full.w) < read.w) read = {of(full.w), of(full.h)};
        }
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(read.w) * static_cast<std::size_t>(read.h) * 4);
    constexpr int format_rgba = 7, few_scans = 32768, just_a_warning = 0;
    if (turbo.decompress(jpeg.get(), in.data(), static_cast<unsigned long>(in.size()), rgba.data(), read.w, 0, read.h, format_rgba, few_scans) != 0 &&
        turbo.error(jpeg.get()) != just_a_warning) return {};
    rgba = upright(rgba, read, way);
    return Picture{to.w, to.h, stands.w, stands.h, "JPEG", {{scaled(rgba.data(), read, to), 100}}};
}

/// libwebpdemux's WebPAnimDecoder, which reads the still ones as well.
struct Webp {
    struct Data { const std::uint8_t* bytes; std::size_t size; };
    struct Info { std::uint32_t w, h, loops, background, frames, more[4]; };
    static constexpr int abi = 0x0107;
    void* (*start)(const Data*, const void*, int);
    int (*info)(const void*, Info*);
    int (*next)(void*, std::uint8_t**, int*);
    void (*end)(void*);
    bool there = false;
    Webp() {
        void* l = ::dlopen("libwebpdemux.so.2", RTLD_NOW | RTLD_LOCAL);
        there = find(l, "WebPAnimDecoderNewInternal", start) && find(l, "WebPAnimDecoderGetInfo", info) &&
                find(l, "WebPAnimDecoderGetNext", next) && find(l, "WebPAnimDecoderDelete", end);
    }
};

std::optional<Picture> webp(Bytes in, const Limits& limits) {
    static const Webp lib;
    const auto says = size_of_webp(in);
    if (!lib.there || !fine(says.w, says.h)) return {};
    const Webp::Data data{in.data(), in.size()};
    const std::unique_ptr<void, void (*)(void*)> webp{lib.start(&data, nullptr, Webp::abi), lib.end};
    Webp::Info info{};
    if (!webp || !lib.info(webp.get(), &info) || !fine(info.w, info.h)) return {};
    Film film{"WebP", {static_cast<int>(info.w), static_cast<int>(info.h)}, info.frames > 1 ? for_moving(limits) : limits};
    std::uint8_t* rgba = nullptr;
    for (int until = 0, before = 0; lib.next(webp.get(), &rgba, &until); before = until)
        if (!film.add(rgba, until - before)) break;
    return film.done();
}

#endif

/// The others: PNG, and on macOS all it knows.
std::optional<Picture> still(Bytes in, const Limits& limits) {
    Size full;
    const char* kind = "";
    if (has(in, 1, "PNG")) full = {static_cast<int>(be(in, 16, 4)), static_cast<int>(be(in, 20, 4))}, kind = "PNG";
    else if (has(in, 0, "\xff\xd8")) full = size_of_jpeg(in), kind = "JPEG";
    else if (has(in, 8, "WEBP")) full = size_of_webp(in), kind = "WebP";
    const bool known = fine(full.w, full.h);
    if (*kind && !known) return {};
    const int way = has(in, 0, "\xff\xd8") ? turned(in) : 1;
    Limits lying = limits;
    if (way >= 5) std::swap(lying.w, lying.h);
    const Size to = known ? box_for(full, lying) : Size{limits.w, limits.h};
    int w = 0, h = 0;
    const std::unique_ptr<unsigned char, void (*)(void*)> rgb{nx_image_still(in.data(), in.size(), to.w, to.h, &w, &h), &std::free};
    if (!rgb) return {};
    Frame f{std::vector<std::uint8_t>(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 255), 100};
    for (std::size_t i = 0; i < f.rgba.size() / 4; ++i) std::copy_n(rgb.get() + i * 3, 3, &f.rgba[i * 4]);
    Size is{w, h};
    f.rgba = upright(f.rgba, is, way);
    if (way >= 5) std::swap(full.w, full.h);
    Picture p{is.w, is.h, known ? full.w : w, known ? full.h : h, kind, {}};
    p.frames.push_back(std::move(f));
    return p;
}

}  // namespace

std::optional<Picture> decode(Bytes in, const Limits& limits) {
    if (limits.w < 1 || limits.h < 1) return {};
    if (has(in, 0, "GIF87a") || has(in, 0, "GIF89a")) return gif(in, limits);
#ifdef NX_SYSTEM_CODECS
    if (has(in, 0, "\xff\xd8")) return jpeg(in, limits);
    if (has(in, 0, "RIFF") && has(in, 8, "WEBP")) return webp(in, limits);
#endif
    return still(in, limits);
}

}  // namespace nx::media

unsigned char* nx_image_decode(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h) {
    const auto p = nx::media::decode({static_cast<const std::uint8_t*>(data), len}, {.w = max_w, .h = max_h, .grow = true, .moving = false});
    if (!p) return nullptr;
    *w = p->w, *h = p->h;
    const auto& rgba = p->frames.front().rgba;
    auto* rgb = static_cast<unsigned char*>(std::malloc(rgba.size() / 4 * 3));
    if (rgb)
        for (std::size_t i = 0; i < rgba.size() / 4; ++i)
            for (std::size_t c = 0; c < 3; ++c) rgb[i * 3 + c] = static_cast<unsigned char>((rgba[i * 4 + c] * rgba[i * 4 + 3] + 128 * (255 - rgba[i * 4 + 3])) / 255);
    return rgb;
}
