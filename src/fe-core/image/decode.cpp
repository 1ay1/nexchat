// decode.cpp: an image file to pixels, for link previews. macOS reads every
// common kind itself (ImageIO); elsewhere it's PNG, with mayag's decoder.

#include "decode.h"

#include <glib.h>

#include <algorithm>
#include <cstdint>

#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#else
#include <mayag/image/png_decode.hpp>

#include <span>
#endif

namespace {

constexpr std::int64_t max_pixels = 64'000'000;   // a small file can claim any size

/// w x h scaled to fit the box, its shape kept.
void fit(std::int64_t w, std::int64_t h, int max_w, int max_h, int& out_w, int& out_h) {
    if (w * max_h > h * max_w) { out_w = max_w; out_h = static_cast<int>(h * max_w / w); }
    else { out_h = max_h; out_w = static_cast<int>(w * max_h / h); }
    out_w = std::max(out_w, 1);
    out_h = std::max(out_h, 1);
}

}  // namespace

#ifdef __APPLE__

unsigned char* nx_image_decode(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h) {
    CFDataRef bytes = CFDataCreate(nullptr, static_cast<const UInt8*>(data), static_cast<CFIndex>(len));
    CGImageSourceRef src = bytes ? CGImageSourceCreateWithData(bytes, nullptr) : nullptr;
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, nullptr) : nullptr;
    unsigned char* rgb = nullptr;
    if (img) {
        const auto iw = static_cast<std::int64_t>(CGImageGetWidth(img)), ih = static_cast<std::int64_t>(CGImageGetHeight(img));
        if (iw > 0 && ih > 0 && iw <= max_pixels / ih) {
            fit(iw, ih, max_w, max_h, *w, *h);
            const std::size_t n = static_cast<std::size_t>(*w) * static_cast<std::size_t>(*h);
            auto* rgba = static_cast<unsigned char*>(g_malloc0(n * 4));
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
                rgb = static_cast<unsigned char*>(g_malloc(n * 3));
                for (std::size_t i = 0; i < n; ++i) std::copy_n(rgba + i * 4, 3, rgb + i * 3);
            }
            CGColorSpaceRelease(space);
            g_free(rgba);
        }
        CGImageRelease(img);
    }
    if (src) CFRelease(src);
    if (bytes) CFRelease(bytes);
    return rgb;
}

#else

unsigned char* nx_image_decode(const void* data, std::size_t len, int max_w, int max_h, int* w, int* h) {
    const std::span png{static_cast<const std::uint8_t*>(data), len};
    // the size it claims, before anything is allocated for it
    if (len < 24) return nullptr;
    const auto be32 = [&](std::size_t at) {
        return static_cast<std::int64_t>(png[at]) << 24 | png[at + 1] << 16 | png[at + 2] << 8 | png[at + 3];
    };
    const std::int64_t iw = be32(16), ih = be32(20);
    if (iw <= 0 || ih <= 0 || iw > max_pixels / ih) return nullptr;
    const mayag::imageio::DecodedImage img = mayag::imageio::decode_png(png);
    if (!img.ok()) return nullptr;

    fit(img.width, img.height, max_w, max_h, *w, *h);
    auto* rgb = static_cast<unsigned char*>(g_malloc(static_cast<std::size_t>(*w) * static_cast<std::size_t>(*h) * 3));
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
