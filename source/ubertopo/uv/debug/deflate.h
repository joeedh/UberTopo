#pragma once

/* A small deflate compressor for the debug renders' PNGs (W6).
 *
 * litestl's io/png.h writes stored (uncompressed) deflate blocks, so a
 * 256 x 256 render is 256 KiB. uvlab writes thousands of them, mostly flat
 * colour, so it compresses them here instead:
 *  - zlib_compress: a zlib stream (RFC 1950) holding one deflate block with
 *    the fixed Huffman codes (RFC 1951, 3.2.6). Matches are greedy, from a
 *    hash of the next three bytes with chains of bounded depth over a 32 KiB
 *    window. No dynamic codes: renders compress 10 to 50 times as it is.
 *  - encode_png_compressed: a PNG whose rows each take the filter (None, Sub
 *    or Up) with the smallest sum of absolute filtered bytes, the usual
 *    heuristic, then that stream in one IDAT chunk.
 * Both are pure functions of their input: the same bytes on every platform.
 *
 * CLAUDENOTE: general-purpose; move into litestl io/png.h as an option of
 * encode() when a litestl change can be pushed. */

#include <cstddef>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/uv/debug/image.h"

namespace ubertopo::uv::debug {

/** @p n bytes at @p data as a zlib stream, into @p out (replaced). */
void zlib_compress(const uint8_t *data, size_t n, litestl::util::Vector<uint8_t> &out);

/** @p img as a compressed RGBA PNG. False for an empty image. */
bool encode_png_compressed(const Image &img, litestl::util::Vector<uint8_t> &out);

/** Writes @p img to @p path as a compressed PNG. */
bool write_png_compressed(const Image &img, const char *path);

} // namespace ubertopo::uv::debug
