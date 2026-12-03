/* Deflate with fixed Huffman codes, and compressed PNGs. See deflate.h. */

#include "ubertopo/uv/debug/deflate.h"

#include <cstdio>
#include <cstring>

#include "litestl/io/png.h"

namespace ubertopo::uv::debug {

namespace util = litestl::util;
namespace png = litestl::io::png;

namespace {

constexpr int kWindow = 32768;
constexpr int kHashBits = 15;
constexpr int kMaxChain = 64;
constexpr int kMinMatch = 3, kMaxMatch = 258;

constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

struct BitWriter {
  util::Vector<uint8_t> &out;
  uint32_t acc = 0;
  int bits = 0;

  /* @p n bits of @p v, least significant first (extra bits, headers) */
  void put(uint32_t v, int n)
  {
    acc |= v << bits;
    bits += n;
    while (bits >= 8) {
      out.append(uint8_t(acc));
      acc >>= 8;
      bits -= 8;
    }
  }
  /* a Huffman code: most significant bit first */
  void code(uint32_t c, int n)
  {
    uint32_t r = 0;
    for (int i = 0; i < n; i++) {
      r = (r << 1) | ((c >> i) & 1u);
    }
    put(r, n);
  }
  void flush()
  {
    if (bits > 0) {
      out.append(uint8_t(acc));
    }
    acc = 0;
    bits = 0;
  }
};

void put_symbol(BitWriter &w, uint32_t s)
{
  if (s < 144) {
    w.code(0x30 + s, 8);
  }
  else if (s < 256) {
    w.code(0x190 + (s - 144), 9);
  }
  else if (s < 280) {
    w.code(s - 256, 7);
  }
  else {
    w.code(0xC0 + (s - 280), 8);
  }
}

void put_match(BitWriter &w, int len, int dist)
{
  int l = 28;
  while (kLenBase[l] > len) {
    l--;
  }
  put_symbol(w, 257 + uint32_t(l));
  w.put(uint32_t(len - kLenBase[l]), kLenExtra[l]);
  int d = 29;
  while (kDistBase[d] > dist) {
    d--;
  }
  w.code(uint32_t(d), 5);
  w.put(uint32_t(dist - kDistBase[d]), kDistExtra[d]);
}

inline uint32_t hash3(const uint8_t *p)
{
  const uint32_t v = uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16);
  return (v * 2654435761u) >> (32 - kHashBits);
}

} // namespace

void zlib_compress(const uint8_t *data, size_t n, util::Vector<uint8_t> &out)
{
  out.clear();
  out.append(0x78); /* CMF: deflate, 32 KiB window */
  out.append(0x01); /* FLG: check bits for 0x78 */
  BitWriter w{out};
  w.put(1, 1); /* BFINAL */
  w.put(1, 2); /* BTYPE 01: fixed Huffman codes */

  util::Vector<int32_t> head, prev;
  head.resize(size_t(1) << kHashBits);
  for (int i = 0; i < head.size(); i++) {
    head[i] = -1;
  }
  prev.resize(kWindow);
  auto insert = [&](size_t i) {
    if (i + 2 < n) {
      const uint32_t h = hash3(data + i);
      prev[int(i & (kWindow - 1))] = head[int(h)];
      head[int(h)] = int32_t(i);
    }
  };

  size_t i = 0;
  while (i < n) {
    int best = 0, best_dist = 0;
    if (i + 2 < n) {
      const size_t limit = n - i < size_t(kMaxMatch) ? n - i : size_t(kMaxMatch);
      int32_t j = head[int(hash3(data + i))];
      for (int chain = 0; chain < kMaxChain && j >= 0 && i - size_t(j) <= size_t(kWindow); chain++) {
        const uint8_t *a = data + i, *b = data + j;
        int len = 0;
        while (size_t(len) < limit && a[len] == b[len]) {
          len++;
        }
        if (len > best) {
          best = len;
          best_dist = int(i - size_t(j));
          if (size_t(len) == limit) {
            break;
          }
        }
        const int32_t nj = prev[int(size_t(j) & (kWindow - 1))];
        if (nj >= j) {
          break; /* the slot was overwritten by a newer position: the chain ends */
        }
        j = nj;
      }
    }
    if (best >= kMinMatch) {
      put_match(w, best, best_dist);
      for (int k = 0; k < best; k++) {
        insert(i + size_t(k));
      }
      i += size_t(best);
    }
    else {
      put_symbol(w, data[i]);
      insert(i);
      i++;
    }
  }
  put_symbol(w, 256); /* end of block */
  w.flush();
  const uint32_t adler = png::adler32(data, n);
  out.append(uint8_t(adler >> 24));
  out.append(uint8_t(adler >> 16));
  out.append(uint8_t(adler >> 8));
  out.append(uint8_t(adler));
}

namespace {

void put32be(util::Vector<uint8_t> &o, uint32_t v)
{
  o.append(uint8_t(v >> 24));
  o.append(uint8_t(v >> 16));
  o.append(uint8_t(v >> 8));
  o.append(uint8_t(v));
}

void put_chunk(util::Vector<uint8_t> &o, const char type[4], const uint8_t *data, size_t n)
{
  put32be(o, uint32_t(n));
  const size_t at = o.size();
  for (int k = 0; k < 4; k++) {
    o.append(uint8_t(type[k]));
  }
  for (size_t k = 0; k < n; k++) {
    o.append(data[k]);
  }
  put32be(o, png::crc32(o.data() + at, n + 4));
}

} // namespace

bool encode_png_compressed(const Image &img, util::Vector<uint8_t> &out)
{
  out.clear();
  if (img.width <= 0 || img.height <= 0) {
    return false;
  }
  const size_t row = size_t(img.width) * 4;
  util::Vector<uint8_t> raw, cand;
  raw.resize((row + 1) * size_t(img.height));
  cand.resize(row);
  for (int y = 0; y < img.height; y++) {
    const uint8_t *cur = img.px.data() + size_t(y) * row;
    const uint8_t *up = y > 0 ? cur - row : nullptr;
    uint8_t *dst = raw.data() + size_t(y) * (row + 1);
    uint64_t best_cost = ~uint64_t(0);
    for (uint8_t f = 0; f < 3; f++) {
      if (f == 2 && !up) {
        continue;
      }
      uint64_t cost = 0;
      for (size_t x = 0; x < row; x++) {
        const uint8_t a = x >= 4 ? cur[x - 4] : 0;
        const uint8_t b = up ? up[x] : 0;
        const uint8_t v = uint8_t(cur[x] - (f == 1 ? a : f == 2 ? b : 0));
        cand[int(x)] = v;
        cost += v < 128 ? v : 256 - v;
      }
      if (cost < best_cost) {
        best_cost = cost;
        dst[0] = f;
        memcpy(dst + 1, cand.data(), row);
      }
    }
  }
  util::Vector<uint8_t> z;
  zlib_compress(raw.data(), raw.size(), z);

  static constexpr uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  for (const uint8_t b : kSignature) {
    out.append(b);
  }
  uint8_t ihdr[13];
  ihdr[0] = uint8_t(uint32_t(img.width) >> 24);
  ihdr[1] = uint8_t(uint32_t(img.width) >> 16);
  ihdr[2] = uint8_t(uint32_t(img.width) >> 8);
  ihdr[3] = uint8_t(uint32_t(img.width));
  ihdr[4] = uint8_t(uint32_t(img.height) >> 24);
  ihdr[5] = uint8_t(uint32_t(img.height) >> 16);
  ihdr[6] = uint8_t(uint32_t(img.height) >> 8);
  ihdr[7] = uint8_t(uint32_t(img.height));
  ihdr[8] = 8;  /* bit depth */
  ihdr[9] = 6;  /* RGBA */
  ihdr[10] = 0; /* deflate */
  ihdr[11] = 0; /* adaptive filters */
  ihdr[12] = 0; /* no interlace */
  put_chunk(out, "IHDR", ihdr, 13);
  put_chunk(out, "IDAT", z.data(), z.size());
  put_chunk(out, "IEND", nullptr, 0);
  return true;
}

bool write_png_compressed(const Image &img, const char *path)
{
  util::Vector<uint8_t> bytes;
  if (!path || !encode_png_compressed(img, bytes)) {
    return false;
  }
  FILE *f = nullptr;
#ifdef _MSC_VER
  if (fopen_s(&f, path, "wb") != 0) {
    f = nullptr;
  }
#else
  f = fopen(path, "wb");
#endif
  if (!f) {
    return false;
  }
  const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  return fclose(f) == 0 && ok;
}

} // namespace ubertopo::uv::debug
