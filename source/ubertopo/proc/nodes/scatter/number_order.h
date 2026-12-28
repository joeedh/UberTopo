#pragma once

/* Sorting many rows by a number. */

#include "litestl/util/vector.h"

#include <bit>
#include <cstdint>
#include <utility>

namespace ubertopo::proc {

/** The places of @p count numbers, the smallest number first, and equal ones in the order in which they are. -0 equals
 * 0, and there may be no NaN. @p number_at gives the number at a place.
 *
 * It sorts by 11 bits at a time, from the lowest to the highest. For many numbers that is far faster than std::sort. */
template <typename NumberAt> litestl::util::Vector<int, 1> order_by_number(int count, const NumberAt &number_at)
{
  constexpr int kBits = 11, kRounds = 6, kDigits = 1 << kBits;
  struct Entry {
    uint64_t key;
    int place;
  };
  litestl::util::Vector<Entry, 1> entries, other;
  entries.reserve_exact(size_t(count));
  entries.resize(size_t(count));
  other.reserve_exact(size_t(count));
  other.resize(size_t(count));
  litestl::util::Vector<uint32_t, 1> starts;
  starts.reserve_exact(kRounds * kDigits);
  starts.resize(kRounds * kDigits);
  Entry *from = entries.data(), *to = other.data();
  for (int i = 0; i < count; i++) {
    /* whole numbers in the order of the doubles: all bits of a negative one turn round, and only the sign of others */
    const uint64_t bits = std::bit_cast<uint64_t>(double(number_at(i)) + 0.0);
    const uint64_t key = bits ^ (bits >> 63 ? ~uint64_t(0) : uint64_t(1) << 63);
    from[i] = Entry{key, i};
    for (int round = 0; round < kRounds; round++) {
      starts.data()[round * kDigits + int(key >> (round * kBits) & (kDigits - 1))]++;
    }
  }
  for (int round = 0; round < kRounds; round++) {
    uint32_t *start = starts.data() + round * kDigits;
    const auto digit = [&](const Entry &e) { return e.key >> (round * kBits) & (kDigits - 1); };
    if (count == 0 || start[digit(from[0])] == uint32_t(count)) {
      continue; /* all have the same digit */
    }
    uint32_t sum = 0;
    for (int d = 0; d < kDigits; d++) {
      sum += std::exchange(start[d], sum);
    }
    for (int i = 0; i < count; i++) {
      to[start[digit(from[i])]++] = from[i];
    }
    std::swap(from, to);
  }
  litestl::util::Vector<int, 1> out;
  out.reserve_exact(size_t(count));
  for (int i = 0; i < count; i++) {
    out.append(from[i].place);
  }
  return out;
}

} // namespace ubertopo::proc
