// SPDX-License-Identifier: MIT
// decode.cpp: one still image file to pixels, for frames.cpp. macOS reads every
// common kind itself (ImageIO); elsewhere it's PNG, with mayag's decoder.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

unsigned char* nx_image_still(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h);

#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#else
#include <mayag/image/png_decode.hpp>

#include <optional>
#include <span>
#include <string_view>
#include <vector>
#endif

namespace {

constexpr std::int64_t max_pixels = 36'000'000;   // a small file can claim any size; an 8K screen is 33

/// w x h scaled to fit the box, its shape kept.
void fit(std::int64_t w, std::int64_t h, int max_w, int max_h, int& out_w, int& out_h) {
    if (w * max_h > h * max_w) { out_w = max_w; out_h = static_cast<int>(h * max_w / w); }
    else { out_h = max_h; out_w = static_cast<int>(w * max_h / h); }
    out_w = std::max(out_w, 1);
    out_h = std::max(out_h, 1);
}

}  // namespace

#ifdef __APPLE__

unsigned char* nx_image_still(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h) {
    CFDataRef bytes = CFDataCreate(nullptr, static_cast<const UInt8*>(data), static_cast<CFIndex>(len));
    CGImageSourceRef src = bytes ? CGImageSourceCreateWithData(bytes, nullptr) : nullptr;
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, nullptr) : nullptr;
    unsigned char* rgb = nullptr;
    if (img) {
        const auto iw = static_cast<std::int64_t>(CGImageGetWidth(img)), ih = static_cast<std::int64_t>(CGImageGetHeight(img));
        if (iw > 0 && ih > 0 && iw <= max_pixels / ih) {
            fit(iw, ih, max_w, max_h, *w, *h);
            const std::size_t n = static_cast<std::size_t>(*w) * static_cast<std::size_t>(*h);
            auto* rgba = static_cast<unsigned char*>(std::calloc(n, 4));
            CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            CGContextRef cx = CGBitmapContextCreate(rgba, static_cast<std::size_t>(*w), static_cast<std::size_t>(*h), 8,
                                                    static_cast<std::size_t>(*w) * 4, space,
                                                    static_cast<std::uint32_t>(kCGImageAlphaNoneSkipLast));
            if (cx) {
                const CGRect all = CGRectMake(0, 0, *w, *h);
                CGContextSetRGBFillColor(cx, 128 / 255.0, 128 / 255.0, 128 / 255.0, 1);
                CGContextFillRect(cx, all);
                CGContextSetInterpolationQuality(cx, kCGInterpolationHigh);
                CGContextDrawImage(cx, all, img);
                CGContextRelease(cx);
                rgb = static_cast<unsigned char*>(std::malloc(n * 3));
                for (std::size_t i = 0; i < n; ++i) std::copy_n(rgba + i * 4, 3, rgb + i * 3);
            }
            CGColorSpaceRelease(space);
            std::free(rgba);
        }
        CGImageRelease(img);
    }
    if (src) CFRelease(src);
    if (bytes) CFRelease(bytes);
    return rgb;
}

#else

namespace {

using Bytes = std::span<const std::uint8_t>;

/// True when a DEFLATE stream unpacks to at most `most` bytes. Counts them and
/// keeps none: a few kilobytes can claim gigabytes.
bool unpacks_within(Bytes in, std::uint64_t most) {
    namespace png = mayag::imageio::detail;
    png::BitReader br{in};
    std::uint64_t n = 0;
    for (bool last = false; !last;) {
        last = br.bits(1) != 0;
        const auto type = br.bits(2);
        if (type == 0) {
            br.align_to_byte();
            const auto lo = br.next_byte(), hi = br.next_byte();
            const unsigned len = lo | hi << 8;
            for (unsigned i = 0; i < len + 2 && !br.overrun(); ++i) (void)br.next_byte();
            n += len;
        } else if (type == 3) {
            return false;
        } else {
            std::vector<int> lit(288, 8), dist(30, 5);
            if (type == 1) {
                std::fill(lit.begin() + 144, lit.begin() + 256, 9);
                std::fill(lit.begin() + 256, lit.begin() + 280, 7);
            } else {
                const std::size_t lits = br.bits(5) + 257, dists = br.bits(5) + 1, codes = br.bits(4) + 4;
                constexpr std::uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                std::vector<int> of(19, 0), all;
                for (std::size_t i = 0; i < codes; ++i) of[order[i]] = static_cast<int>(br.bits(3));
                png::Huffman h;
                h.build(of);
                while (all.size() < lits + dists) {
                    const int s = h.decode(br);
                    if (s < 0 || br.overrun() || (s == 16 && all.empty())) return false;
                    if (s < 16) all.push_back(s);
                    else if (s == 16) all.insert(all.end(), 3 + br.bits(2), int{all.back()});
                    else all.insert(all.end(), s == 17 ? 3 + br.bits(3) : 11 + br.bits(7), 0);
                }
                if (all.size() != lits + dists) return false;
                lit.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(lits));
                dist.assign(all.begin() + static_cast<std::ptrdiff_t>(lits), all.end());
            }
            png::Huffman l, d;
            l.build(lit);
            d.build(dist);
            for (;;) {
                const int s = l.decode(br);
                if (s < 0 || br.overrun() || n > most) return false;
                if (s == 256) break;
                if (s < 256) { ++n; continue; }
                if (s - 257 >= 29) return false;
                n += static_cast<unsigned>(png::len_base[s - 257]) + br.bits(png::len_extra[s - 257]);
                const int at = d.decode(br);
                if (at < 0 || at >= 30) return false;
                (void)br.bits(png::dist_extra[at]);
            }
        }
        if (br.overrun() || n > most) return false;
    }
    return true;
}

/// The size a PNG says it has, when unpacking it takes no more memory than an
/// image of that size does.
bool affordable(Bytes png) {
    const auto be32 = [&](std::size_t at) {
        return std::uint32_t{png[at]} << 24 | std::uint32_t{png[at + 1]} << 16 | std::uint32_t{png[at + 2]} << 8 | png[at + 3];
    };
    std::int64_t w = 0, h = 0, bits = 0;
    std::vector<std::uint8_t> packed;
    for (std::size_t at = 8; at + 12 <= png.size();) {
        const std::size_t len = be32(at);
        const std::string_view tag{reinterpret_cast<const char*>(png.data()) + at + 4, 4};
        if (len > png.size() - at - 12) break;
        const auto body = png.subspan(at + 8, len);
        if ((tag == "IHDR") != (at == 8)) return false;   // the first, and only one
        if (tag == "IHDR") {
            if (len != 13) return false;
            w = be32(at + 8), h = be32(at + 12);
            constexpr int channels[7] = {1, 0, 3, 1, 2, 0, 4};
            bits = body[9] < 7 && body[8] <= 16 ? channels[body[9]] * body[8] : 0;
            if (w <= 0 || h <= 0 || bits == 0 || w > max_pixels / h) return false;
        } else if (tag == "IDAT") {
            packed.insert(packed.end(), body.begin(), body.end());
        } else if (tag == "IEND") {
            break;
        }
        at += len + 12;
    }
    // each row has a byte in front, and interlaced there are up to twice the rows
    return packed.size() > 2 && unpacks_within(Bytes{packed}.subspan(2), static_cast<std::uint64_t>(w * h * bits / 8 + (h + 8) * 4));
}

}  // namespace

unsigned char* nx_image_still(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h) {
    const std::span png{static_cast<const std::uint8_t*>(data), len};
    if (png.size() < 33 || !affordable(png)) return nullptr;
    const mayag::imageio::DecodedImage img = mayag::imageio::decode_png(png);
    if (!img.ok()) return nullptr;

    fit(img.width, img.height, max_w, max_h, *w, *h);
    auto* rgb = static_cast<unsigned char*>(std::malloc(static_cast<std::size_t>(*w) * static_cast<std::size_t>(*h) * 3));
    // each pixel is the average of the ones it stands for
    for (int y = 0; y < *h; ++y) {
        const std::int64_t y0 = std::int64_t{y} * img.height / *h, y1 = std::max(y0 + 1, std::int64_t{y + 1} * img.height / *h);
        for (int x = 0; x < *w; ++x) {
            const std::int64_t x0 = std::int64_t{x} * img.width / *w, x1 = std::max(x0 + 1, std::int64_t{x + 1} * img.width / *w);
            std::int64_t sum[3] = {};
            for (std::int64_t sy = y0; sy < y1; ++sy)
                for (std::int64_t sx = x0; sx < x1; ++sx) {
                    const std::uint8_t* p = &img.rgba[static_cast<std::size_t>((sy * img.width + sx) * 4)];
                    for (int c = 0; c < 3; ++c) sum[c] += (p[c] * p[3] + 128 * (255 - p[3])) / 255;
                }
            unsigned char* o = rgb + (static_cast<std::size_t>(y) * static_cast<std::size_t>(*w) + static_cast<std::size_t>(x)) * 3;
            for (int c = 0; c < 3; ++c) o[c] = static_cast<unsigned char>(sum[c] / ((y1 - y0) * (x1 - x0)));
        }
    }
    return rgb;
}

#endif
