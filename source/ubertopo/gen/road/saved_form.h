#pragma once

/* What the saved forms of the types of gen/road/ share. The hash of such a value is that of its saved form, so nothing
 * can be in the one and not in the other. */

#include "ubertopo/proc/value/object.h"

#include "litestl/io/bytes.h"

#include <bit>
#include <cmath>

namespace ubertopo::road {

using litestl::io::ByteReader;
using litestl::io::ByteWriter;

inline void put_number(ByteWriter &w, double v)
{
  w.u64(std::bit_cast<uint64_t>(v));
}
inline double read_number(ByteReader &r)
{
  return std::bit_cast<double>(r.u64());
}

/** Whether @p v has a single saved form, which holds for every finite number except -0. */
inline bool is_plain(double v)
{
  return std::isfinite(v) && !(v == 0 && std::signbit(v));
}

/** How many entries follow. If the bytes that are left can't hold that many, the reader fails and there are none. */
inline int read_count(ByteReader &r, size_t least_bytes)
{
  const uint32_t count = r.u32();
  if (r.failed() || count > r.remaining() / least_bytes) {
    r.view(size_t(r.remaining()) + 1); /* fails */
    return 0;
  }
  return int(count);
}

/** @p write is a function (const T &, ByteWriter &). */
template <typename T, typename Write> void hash_written(const T &v, Write &&write, litestl::hash::Hasher128 &h)
{
  ByteWriter w;
  write(v, w);
  h.raw_bytes(w.data(), w.size());
}
template <typename T, typename Write> void append_written(const T &v, Write &&write, proc::string &out)
{
  ByteWriter w;
  write(v, w);
  proc::append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

} // namespace ubertopo::road
