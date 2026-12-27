#pragma once

/* The estimates of memory (proc/value/bytes.h, TypeFns::bytes and TypeFns::parts, Cache::bytes) beside what litestl's
 * allocator counts. */

#include "proc_bench.h"

#include "litestl/util/alloc.h"

namespace ubertopo::test {

inline int64_t allocated_bytes()
{
  return int64_t(litestl::alloc::getMemorySize());
}

/** The estimate for a value with its parts, each once. */
inline int64_t estimate_with_parts(const TypeFns &fns, const Object &v)
{
  std::set<const Object *> seen = {&v};
  int64_t sum = fns.bytes(v);
  Vector<Part> parts;
  if (fns.parts) {
    fns.parts(v, parts);
  }
  for (const Part &part : parts) {
    sum += seen.insert(part.object).second ? part.bytes(*part.object) : 0;
  }
  return sum;
}

struct Size {
  int64_t counted = 0, real = 0;
  bool good() const
  {
    return counted >= real * 3 / 4 && counted <= real * 5 / 4;
  }
};

/** What the cache says it takes, and what litestl gets back when it is cleared. The result and the state go first. */
inline Size measure(Bench &b)
{
  b.r = RunResult();
  b.state = State();
  Size s;
  s.counted = b.cache.bytes();
  const int64_t before = allocated_bytes();
  b.cache.clear();
  s.real = before - allocated_bytes();
  return s;
}

inline void print(const char *what, Size s)
{
  printf("  %-52s %10.4f MB counted, %10.4f MB real (%.2f)\n", what, double(s.counted) * 1e-6, double(s.real) * 1e-6,
         double(s.counted) / double(s.real));
}

inline bool good_size(const char *what, Size s)
{
  if (!s.good()) {
    print(what, s);
  }
  return s.good();
}

} // namespace ubertopo::test
