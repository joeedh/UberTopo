#pragma once

/* Sorting by id, which the evaluator does more than anything else. */

#include "litestl/util/hash128.h"
#include "litestl/util/vector.h"

#include <algorithm>
#include <bit>
#include <functional>

namespace ubertopo::proc {

/** Sorts @p items by the id that @p id_of finds in an item. Items with equal ids can end in any order.
 *
 * - A list that is in order already costs one pass, and any other shows after a few items that it isn't.
 * - Ids are hashes, so their first bits divide them into small groups of about equal size. Sorting those takes about
 *   a third of the time that sorting the whole list does. Ids that aren't spread like that take a little longer. */
template <typename V, typename IdOf = std::identity> void sort_by_id(V &items, IdOf id_of = {})
{
  /* plain pointers, as Vector's iterators are slower */
  auto *begin = items.data(), *end = begin + items.size();
  if (std::ranges::is_sorted(begin, end, std::less<>(), id_of)) {
    return;
  }
  const size_t count = items.size();
  if (count < 256) {
    std::ranges::sort(begin, end, std::less<>(), id_of);
    return;
  }
  /* 8 to 16 items for each group */
  const int bits = std::min(std::bit_width(count) - 4, 20);
  const auto group_of = [&](const auto &item) {
    const litestl::hash::Hash128 &id = std::invoke(id_of, item);
    return size_t(id.hi >> (64 - bits));
  };
  litestl::util::Vector<uint32_t> starts;
  starts.reserve_exact((size_t(1) << bits) + 1);
  starts.resize((size_t(1) << bits) + 1);
  for (const auto *item = begin; item != end; item++) {
    starts[int(group_of(*item)) + 1]++;
  }
  for (size_t group = 1; group < starts.size(); group++) {
    starts[int(group)] += starts[int(group) - 1];
  }
  V sorted;
  sorted.reserve_exact(count);
  sorted.resize(count);
  auto *to = sorted.data();
  for (const auto *item = begin; item != end; item++) {
    to[starts[int(group_of(*item))]++] = *item;
  }
  /* now each start is where its group ends */
  uint32_t from = 0;
  for (size_t group = 0; group + 1 < starts.size(); group++) {
    const uint32_t until = starts[int(group)];
    if (until - from > 1) {
      std::ranges::sort(to + from, to + until, std::less<>(), id_of);
    }
    from = until;
  }
  items = std::move(sorted);
}

/** Sorts @p ids and leaves each once. */
template <typename V> void sort_ids_once(V &ids)
{
  sort_by_id(ids);
  auto *begin = ids.data(), *end = begin + ids.size();
  ids.resize(size_t(std::unique(begin, end) - begin));
}

} // namespace ubertopo::proc
