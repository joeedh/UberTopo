#pragma once

/* Estimates of the memory that values take, for the cache's limit and for RunLimits::max_bytes. They follow
 * how litestl's containers grow. Nothing depends on them but which results are kept and when a run is
 * too large, so they need not be exact. */

#include "ubertopo/proc/text/text.h"

namespace ubertopo::proc {

/** What litestl's allocator adds to each block and counts with it. Other allocators add about as much. */
inline constexpr int64_t kBlockBytes = 48;

/** The block of a vector that got its elements one at a time; 0 if they are in the vector itself. What
 * the elements point to isn't in it. */
template <typename T, int kInlined> int64_t heap_bytes(const Vector<T, kInlined> &v)
{
  const int64_t size = int64_t(v.size());
  if (size == 0 || v.hasStaticStorage()) {
    return 0;
  }
  int64_t room = kInlined;
  while (room < size) {
    room = 2 * (room + 2) - (room + 1) / 2; /* Vector::grown_capacity() */
  }
  return kBlockBytes + room * int64_t(sizeof(T));
}

/** The same for one with exactly the room it needs. */
template <typename T, int kInlined> int64_t exact_bytes(const Vector<T, kInlined> &v)
{
  return v.hasStaticStorage() ? 0 : kBlockBytes + int64_t(v.size() * sizeof(T));
}

inline int64_t heap_bytes(const string &s)
{
  return s.capacity() > string().capacity() ? kBlockBytes + int64_t(s.capacity()) + 1 : 0;
}

} // namespace ubertopo::proc
