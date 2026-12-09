/* uvlab's output (plan 2026-12-02-uv-generation W6; tests/uvlab/lab.h):
 *  - determinism: running the same selection twice into two directories
 *    gives the same bytes in every file (index.html, summary.json, and each
 *    run's metrics.json, report.html and PNGs, found through summary.json);
 *  - the pages are self-contained: no scripts, no absolute links;
 *  - the compressed PNGs decode: a small inflater (fixed and stored blocks,
 *    which is all litestl's deflate::zlibCompress writes) and PNG
 *    unfiltering give back the
 *    image's pixels, on renders and on synthetic images that exercise long
 *    matches, far distances and incompressible data;
 *  - parse_args accepts the documented forms and rejects bad ones. */

#include <cstdio>
#include <cstring>
#include <string_view>

#include "support/json.h"
#include "litestl/io/deflate.h"
#include "ubertopo/uv/debug/image.h"
#include "ut_test.h"
#include "uvlab/lab.h"

using namespace ubertopo;
using namespace ubertopo::test;
namespace util = litestl::util;

namespace {

/* ---- a small inflater ---- */

struct BitReader {
  const uint8_t *p;
  size_t n, pos = 0;
  int bit = 0;
  bool bad = false;

  uint32_t bits(int k) /* least significant first */
  {
    uint32_t v = 0;
    for (int i = 0; i < k; i++) {
      if (pos >= n) {
        bad = true;
        return 0;
      }
      v |= uint32_t((p[pos] >> bit) & 1u) << i;
      if (++bit == 8) {
        bit = 0;
        pos++;
      }
    }
    return v;
  }
  uint32_t code(int k) /* a Huffman code, most significant first */
  {
    uint32_t v = 0;
    for (int i = 0; i < k; i++) {
      v = (v << 1) | bits(1);
    }
    return v;
  }
};

constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

uint32_t fixed_symbol(BitReader &r)
{
  uint32_t c = r.code(7);
  if (c <= 23) {
    return 256 + c;
  }
  c = (c << 1) | r.bits(1);
  if (c >= 0x30 && c <= 0xBF) {
    return c - 0x30;
  }
  if (c >= 0xC0 && c <= 0xC7) {
    return 280 + (c - 0xC0);
  }
  c = (c << 1) | r.bits(1);
  return 144 + (c - 0x190);
}

uint32_t adler32(const uint8_t *d, size_t n)
{
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < n; i++) {
    a = (a + d[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  return (b << 16) | a;
}

bool zlib_inflate(const uint8_t *z, size_t n, util::Vector<uint8_t> &out)
{
  out.clear();
  if (n < 6 || (z[0] & 15) != 8 || ((uint32_t(z[0]) << 8) | z[1]) % 31 != 0 || (z[1] & 0x20)) {
    return false;
  }
  BitReader r{z + 2, n - 6};
  bool last = false;
  while (!last && !r.bad) {
    last = r.bits(1) != 0;
    const uint32_t type = r.bits(2);
    if (type == 0) {
      if (r.bit) {
        r.bit = 0;
        r.pos++;
      }
      const uint32_t len = r.bits(16), nlen = r.bits(16);
      if ((len ^ 0xFFFFu) != nlen) {
        return false;
      }
      for (uint32_t i = 0; i < len; i++) {
        out.append(uint8_t(r.bits(8)));
      }
      continue;
    }
    if (type != 1) {
      return false; /* zlibCompress never writes dynamic blocks */
    }
    for (;;) {
      const uint32_t s = fixed_symbol(r);
      if (r.bad || s > 285) {
        return false;
      }
      if (s < 256) {
        out.append(uint8_t(s));
        continue;
      }
      if (s == 256) {
        break;
      }
      const uint32_t li = s - 257;
      const uint32_t len = kLenBase[li] + r.bits(kLenExtra[li]);
      const uint32_t di = r.code(5);
      if (di > 29) {
        return false;
      }
      const uint32_t dist = kDistBase[di] + r.bits(kDistExtra[di]);
      if (dist > uint32_t(out.size())) {
        return false;
      }
      const size_t from = size_t(out.size()) - dist;
      for (uint32_t i = 0; i < len; i++) {
        const uint8_t v = out[int(from + i)]; /* a copy: append may reallocate */
        out.append(v);
      }
    }
  }
  if (r.bad) {
    return false;
  }
  const uint8_t *t = z + n - 4;
  const uint32_t want = (uint32_t(t[0]) << 24) | (uint32_t(t[1]) << 16) | (uint32_t(t[2]) << 8) | t[3];
  return want == adler32(out.data(), size_t(out.size()));
}

uint32_t be32(const uint8_t *p)
{
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

/* An RGBA PNG (as encode_png_compressed writes; IDAT chunks joined) to pixels. */
bool decode_png(const uint8_t *d, size_t n, int &w, int &h, util::Vector<uint8_t> &px)
{
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (n < 8 || memcmp(d, sig, 8) != 0) {
    return false;
  }
  util::Vector<uint8_t> idat;
  w = h = 0;
  for (size_t p = 8; p + 12 <= n;) {
    const uint32_t len = be32(d + p);
    if (p + 12 + len > n) {
      return false;
    }
    const uint8_t *type = d + p + 4, *body = d + p + 8;
    if (!memcmp(type, "IHDR", 4)) {
      w = int(be32(body));
      h = int(be32(body + 4));
      if (body[8] != 8 || body[9] != 6 || body[12] != 0) {
        return false;
      }
    }
    else if (!memcmp(type, "IDAT", 4)) {
      for (uint32_t i = 0; i < len; i++) {
        idat.append(body[i]);
      }
    }
    p += 12 + len;
  }
  util::Vector<uint8_t> raw;
  if (w <= 0 || h <= 0 || !zlib_inflate(idat.data(), size_t(idat.size()), raw)) {
    return false;
  }
  const size_t row = size_t(w) * 4;
  if (size_t(raw.size()) != (row + 1) * size_t(h)) {
    return false;
  }
  px.resize(row * size_t(h));
  for (int y = 0; y < h; y++) {
    const uint8_t f = raw[int(size_t(y) * (row + 1))];
    const uint8_t *src = raw.data() + size_t(y) * (row + 1) + 1;
    uint8_t *dst = px.data() + size_t(y) * row;
    const uint8_t *up = y ? dst - row : nullptr;
    for (size_t x = 0; x < row; x++) {
      const uint8_t a = x >= 4 ? dst[x - 4] : 0, b = up ? up[x] : 0;
      switch (f) {
        case 0: dst[x] = src[x]; break;
        case 1: dst[x] = uint8_t(src[x] + a); break;
        case 2: dst[x] = uint8_t(src[x] + b); break;
        default: return false; /* the encoder uses None, Sub and Up only */
      }
    }
  }
  return true;
}

bool roundtrip(const uv::debug::Image &img)
{
  util::Vector<uint8_t> png, px;
  if (!uv::debug::encode_png_compressed(img, png)) {
    return false;
  }
  int w, h;
  return decode_png(png.data(), size_t(png.size()), w, h, px) && w == img.width && h == img.height &&
         px.size() == img.px.size() && memcmp(px.data(), img.px.data(), size_t(px.size())) == 0;
}

void test_png_synthetic()
{
  uint64_t s = 0x9E3779B97F4A7C15ull;
  auto rnd = [&]() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return uint8_t(s >> 24);
  };
  for (int kind = 0; kind < 4; kind++) {
    for (const int size : {1, 3, 64, 200}) {
      uv::debug::Image img;
      img.width = size;
      img.height = size + 1;
      img.px.resize(size_t(img.width) * size_t(img.height) * 4);
      for (int i = 0; i < img.px.size(); i++) {
        switch (kind) {
          case 0: img.px[i] = 0x55; break;                            /* flat: long matches */
          case 1: img.px[i] = rnd(); break;                           /* noise: literals */
          case 2: img.px[i] = uint8_t((i / 4) % 251 + (i & 3)); break; /* a ramp */
          default: img.px[i] = (i / 40000) % 2 ? rnd() : uint8_t(i % 7); break; /* far repeats */
        }
      }
      UT_CHECK(roundtrip(img));
    }
  }
  /* raw zlib, over the window and at its edge */
  util::Vector<uint8_t> data, z, back;
  for (int i = 0; i < 100000; i++) {
    const uint8_t v = i < 40000 ? rnd() : data[i - 32768];
    data.append(v);
  }
  UT_CHECK(litestl::io::deflate::zlibCompress(data.data(), size_t(data.size()), z));
  UT_CHECK(zlib_inflate(z.data(), size_t(z.size()), back));
  UT_CHECK(back.size() == data.size() && memcmp(back.data(), data.data(), size_t(data.size())) == 0);
  UT_CHECK(z.size() < data.size() / 2);
  UT_CHECK(litestl::io::deflate::zlibCompress(nullptr, 0, z));
  UT_CHECK(zlib_inflate(z.data(), size_t(z.size()), back) && back.size() == 0);
}

/* ---- running uvlab ---- */

bool run(const char *out_dir, const char *cases, const char *coords)
{
  util::string o = "--out=";
  o += out_dir;
  util::string c = "--cases=";
  c += cases;
  util::string k = "--coords=";
  k += coords;
  const char *argv[] = {"ut_uvlab", o.c_str(), c.c_str(), k.c_str(), "--views=all", "--size=96", "--quiet"};
  uvlab::Options opt;
  util::string err;
  if (!uvlab::parse_args(int(sizeof(argv) / sizeof(argv[0])), argv, opt, err)) {
    fprintf(stderr, "parse_args: %s\n", err.c_str());
    return false;
  }
  return uvlab::run_lab(opt) == 0;
}

bool read(const util::string &dir, std::string_view name, util::Vector<char> &out)
{
  const util::string p = blend::join_path(std::string_view(dir), name);
  return json::read_file(p.c_str(), out);
}

/* Compares one file of the two runs; returns whether both exist and match. */
bool same_file(const util::string &a, const util::string &b, std::string_view name, uint32_t &files)
{
  util::Vector<char> x, y;
  const bool ok = read(a, name, x) && read(b, name, y) && x.size() == y.size() &&
                  memcmp(x.data(), y.data(), size_t(x.size())) == 0;
  if (!ok) {
    fprintf(stderr, "differs or missing: %.*s\n", int(name.size()), name.data());
  }
  files++;
  return ok;
}

bool self_contained(const util::Vector<char> &t)
{
  const std::string_view s(t.data(), size_t(t.size()));
  return s.find("<script") == std::string_view::npos && s.find("http://") == std::string_view::npos &&
         s.find("https://") == std::string_view::npos && s.find("src=\"/") == std::string_view::npos &&
         s.find("href=\"/") == std::string_view::npos && s.find(":\\") == std::string_view::npos;
}

void test_determinism()
{
  /* a few groups' worth: input UVs, pins, a refusal, a NoTess face, lattice */
  const char *cases = "S1,P1,P7,T1,F2,G2";
  const util::string a = "uvlab_determinism_a", b = "uvlab_determinism_b";
  UT_CHECK(run(a.c_str(), cases, "all"));
  UT_CHECK(run(b.c_str(), cases, "all"));
  uint32_t files = 0, pngs = 0, decoded = 0;
  UT_CHECK(same_file(a, b, "index.html", files));
  UT_CHECK(same_file(a, b, "summary.json", files));
  util::Vector<char> text;
  UT_CHECK(read(a, "index.html", text) && self_contained(text));
  UT_CHECK(read(a, "summary.json", text));
  json::Doc d;
  UT_CHECK(d.parse(std::string_view(text.data(), size_t(text.size()))));
  const json::Ref rows = d.root().get("rows");
  UT_CHECK(rows.size() > 10);
  uint32_t runs = 0;
  for (json::Ref row = rows.first(); row.valid(); row = row.next()) {
    for (json::Ref r = row.get("runs").first(); r.valid(); r = r.next()) {
      runs++;
      const util::string dir = blend::detail::to_string(r.get("dir").str());
      UT_CHECK(!r.get("error").valid());
      UT_CHECK(same_file(a, b, std::string_view(blend::join_path(std::string_view(dir), "metrics.json")), files));
      UT_CHECK(same_file(a, b, std::string_view(blend::join_path(std::string_view(dir), "report.html")), files));
      util::Vector<char> page;
      UT_CHECK(read(a, std::string_view(blend::join_path(std::string_view(dir), "report.html")), page) &&
               self_contained(page));
      /* the images are listed in metrics.json */
      util::Vector<char> mj;
      json::Doc md;
      UT_CHECK(read(a, std::string_view(blend::join_path(std::string_view(dir), "metrics.json")), mj) &&
               md.parse(std::string_view(mj.data(), size_t(mj.size()))));
      for (json::Ref im = md.root().get("images").first(); im.valid(); im = im.next()) {
        const util::string f = blend::join_path(std::string_view(dir), im.str());
        UT_CHECK(same_file(a, b, std::string_view(f), files));
        pngs++;
        util::Vector<char> png;
        util::Vector<uint8_t> px;
        int w = 0, h = 0;
        if (read(a, std::string_view(f), png) &&
            decode_png(reinterpret_cast<const uint8_t *>(png.data()), size_t(png.size()), w, h, px) && w == 96 &&
            h >= 96) /* metric views add a legend strip below */
        {
          decoded++;
        }
      }
    }
  }
  printf("determinism: %u runs, %u files compared, %u PNGs (%u decoded)\n", runs, files, pngs, decoded);
  UT_CHECK(pngs > 50 && decoded == pngs);
}

void test_args()
{
  uvlab::Options o;
  util::string err;
  {
    const char *argv[] = {"x", "--out", "d", "--cases=G,S1", "--methods=planar", "--coords=float,lattice",
                          "--sweep=all", "--views=checker,angle", "--size=128", "--timing"};
    UT_CHECK(uvlab::parse_args(10, argv, o, err));
    UT_CHECK(o.select.size() == 2 && o.methods.size() == 1 && o.views.size() == 2 && o.size == 128 && o.timing);
    UT_CHECK(o.coords == (uvcases::kFloat | uvcases::kLattice) && o.sweep == uvcases::Sweep::All);
  }
  const char *bad[][3] = {{"x", "--cases=S1", nullptr},          {"x", "--out=d", "--methods=nope"},
                          {"x", "--out=d", "--coords=int"},      {"x", "--out=d", "--size=9999"},
                          {"x", "--out=d", "--views=sideways"},  {"x", "--out=d", "--frobnicate"}};
  for (const auto &argv : bad) {
    uvlab::Options b;
    const int argc = argv[2] ? 3 : 2;
    UT_CHECK(!uvlab::parse_args(argc, argv, b, err));
  }
  /* an unknown case is found when the cases are selected: run_lab returns 2 */
  {
    const char *argv[] = {"x", "--out=uvlab_bad_case", "--cases=Q9", "--quiet"};
    uvlab::Options b;
    UT_CHECK(uvlab::parse_args(4, argv, b, err));
    UT_CHECK(uvlab::run_lab(b) == 2);
  }
}

} // namespace

int main()
{
  test_png_synthetic();
  test_args();
  test_determinism();
  return ut_test_end();
}
