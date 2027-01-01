#pragma once

/** \file
 * One block of memory for the syntax tree and all values of a program. It is freed as a whole, so lists that contain
 * themselves and programs that stop at a fault leak nothing. */

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

#include "litestl/util/alloc.h"
#include "litestl/util/vector.h"

namespace ubertopo::implicit::lang {

class Memory {
public:
  Memory() = default;
  Memory(const Memory &) = delete;
  Memory &operator=(const Memory &) = delete;
  ~Memory()
  {
    for (void *chunk : chunks_) {
      litestl::alloc::release(chunk);
    }
  }

  template <typename T, typename... Args> T *make(Args &&...args)
  {
    static_assert(std::is_trivially_destructible_v<T> && alignof(T) <= kAlign);
    return new (bytes(sizeof(T))) T{std::forward<Args>(args)...};
  }
  /** Null for 0 elements. */
  template <typename T> T *array(size_t count)
  {
    static_assert(std::is_trivially_destructible_v<T> && alignof(T) <= kAlign);
    if (count == 0) {
      return nullptr;
    }
    T *items = static_cast<T *>(bytes(sizeof(T) * count));
    for (size_t i = 0; i < count; i++) {
      new (items + i) T();
    }
    return items;
  }

private:
  static constexpr size_t kAlign = 8, kFirst = 16 << 10, kMost = 1 << 20;

  void *bytes(size_t size)
  {
    size = (size + kAlign - 1) / kAlign * kAlign;
    if (size > left_) {
      const size_t chunk = size > next_ ? size : next_;
      at_ = static_cast<char *>(litestl::alloc::alloc("implicit program", chunk));
      left_ = chunk;
      chunks_.append(at_);
      next_ = next_ < kMost ? 2 * next_ : kMost;
    }
    char *result = at_;
    at_ += size;
    left_ -= size;
    return result;
  }

  litestl::util::Vector<void *> chunks_;
  char *at_ = nullptr;
  size_t left_ = 0, next_ = kFirst;
};

} // namespace ubertopo::implicit::lang
