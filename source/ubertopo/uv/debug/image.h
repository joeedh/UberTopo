#pragma once

/* RGBA8 images for the UV debug renders (plan 2026-12-02-uv-generation §6,
 * W4): the pixel store, integer alpha blending, a content hash for golden
 * tests, and PNG output through litestl io/png.h.
 *
 * Every operation here is integer arithmetic, so an image is the same, byte
 * for byte, on every platform (P1). */

#include <cstdint>

#include "litestl/util/hash128.h"
#include "litestl/util/vector.h"

namespace ubertopo::uv::debug {

struct Rgba {
  uint8_t r = 0, g = 0, b = 0, a = 255;

  constexpr bool operator==(const Rgba &o) const = default;
};

/** A tightly packed RGBA8 image, row 0 at the top. */
struct Image {
  int width = 0, height = 0;
  litestl::util::Vector<uint8_t> px; /* width * height * 4 */

  /** Resizes to @p w by @p h and fills it with @p c. */
  void reset(int w, int h, Rgba c);

  bool inside(int x, int y) const
  {
    return x >= 0 && y >= 0 && x < width && y < height;
  }
  Rgba at(int x, int y) const
  {
    const uint8_t *p = px.data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
    return Rgba{p[0], p[1], p[2], p[3]};
  }
  void set(int x, int y, Rgba c)
  {
    uint8_t *p = px.data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
  }

  /** Blends @p c over pixel (x, y) with coverage @p a (0..255):
   * dst = (c a + dst (255 - a) + 127) / 255 per colour channel, alpha kept.
   * Pixels outside the image are ignored. */
  void blend(int x, int y, Rgba c, uint32_t a);

  /** SipHash-128 of the width, the height and the pixel bytes: the golden
   * value of a render. */
  litestl::hash::Hash128 hash() const;
};

/** The image as PNG bytes (RGBA, 8 bits, stored deflate). False for an empty
 * image. */
bool encode_png(const Image &img, litestl::util::Vector<uint8_t> &out);

/** Writes the image to @p path as PNG. */
bool write_png(const Image &img, const char *path);

/** The image as a compressed RGBA PNG (litestl io/png.h's Deflate option:
 * per-row None/Sub/Up filters, one fixed-Huffman deflate block). False for an
 * empty image. A pure function of the pixels: the same bytes everywhere. */
bool encode_png_compressed(const Image &img, litestl::util::Vector<uint8_t> &out);

/** Writes @p img to @p path as a compressed PNG. */
bool write_png_compressed(const Image &img, const char *path);

} // namespace ubertopo::uv::debug
