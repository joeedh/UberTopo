/* RGBA8 images for the UV debug renders. See image.h. */

#include "ubertopo/uv/debug/image.h"

#include "litestl/io/png.h"

namespace ubertopo::uv::debug {

namespace png = litestl::io::png;

void Image::reset(int w, int h, Rgba c)
{
  width = w > 0 ? w : 0;
  height = h > 0 ? h : 0;
  px.resize(width * height * 4);
  for (int i = 0; i < width * height; i++) {
    uint8_t *p = px.data() + size_t(i) * 4;
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
  }
}

void Image::blend(int x, int y, Rgba c, uint32_t a)
{
  if (!inside(x, y) || a == 0) {
    return;
  }
  if (a > 255) {
    a = 255;
  }
  uint8_t *p = px.data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
  const uint8_t src[3] = {c.r, c.g, c.b};
  for (int k = 0; k < 3; k++) {
    p[k] = uint8_t((uint32_t(src[k]) * a + uint32_t(p[k]) * (255 - a) + 127) / 255);
  }
}

litestl::hash::Hash128 Image::hash() const
{
  litestl::hash::SipHash128 h;
  const uint32_t dims[2] = {uint32_t(width), uint32_t(height)};
  h.put(dims, sizeof(dims));
  h.put(px.data(), size_t(px.size()));
  return h.finish();
}

bool encode_png(const Image &img, litestl::util::Vector<uint8_t> &out)
{
  return png::encode(img.px.data(), img.width, img.height, 4, out);
}

bool write_png(const Image &img, const char *path)
{
  return png::write(path, img.px.data(), img.width, img.height, 4);
}

bool encode_png_compressed(const Image &img, litestl::util::Vector<uint8_t> &out)
{
  return png::encode(img.px.data(), img.width, img.height, 4, out, png::Compression::Deflate);
}

bool write_png_compressed(const Image &img, const char *path)
{
  return png::write(path, img.px.data(), img.width, img.height, 4, png::Compression::Deflate);
}

} // namespace ubertopo::uv::debug
