#include "ubertopo/proc/run/sorted_ids.h"

#include "ubertopo/proc/value/sort_ids.h"

#include <algorithm>

namespace ubertopo::proc {

void SortedIds::lend(std::span<const PersistentId> sorted)
{
  own_.clear();
  lent_ = sorted;
}

void SortedIds::take(Vector<PersistentId> sorted)
{
  own_ = std::move(sorted);
  lent_ = {};
}

void SortedIds::add(std::span<const PersistentId> sorted)
{
  const std::span<const PersistentId> have = all();
  if (sorted.data() == have.data() && sorted.size() == have.size()) {
    return;
  }
  if (have.empty()) {
    return lend(sorted);
  }
  /* mostly they are all there already, as when rows name each other */
  if (std::ranges::includes(have, sorted)) {
    return;
  }
  Vector<PersistentId> both;
  both.reserve_exact(have.size() + sorted.size());
  const PersistentId *a = have.data(), *a_end = a + have.size();
  const PersistentId *b = sorted.data(), *b_end = b + sorted.size();
  while (a != a_end || b != b_end) {
    const bool first = b == b_end || (a != a_end && !(*b < *a));
    if (first && b != b_end && *a == *b) {
      b++;
    }
    both.append(first ? *a++ : *b++);
  }
  take(std::move(both));
}

/* The elements, sorted. One list that the value keeps in order is used as it is. */
static std::span<const PersistentId> sort_elements(IdList &list)
{
  if (list.elements.size() == 0 && list.ready_elements.size() == 1) {
    return list.ready_elements[0].sorted;
  }
  size_t count = list.elements.size();
  for (const IdList::Ready &ready : list.ready_elements) {
    count += ready.sorted.size();
  }
  list.elements.reserve_exact(count);
  for (const IdList::Ready &ready : list.ready_elements) {
    list.elements.concat(ready.sorted);
  }
  list.ready_elements.clear();
  sort_by_id(list.elements);
  return std::span<const PersistentId>(list.elements.data(), list.elements.size());
}

bool sort_ids(IdList &list, SortedIds &out, string &why)
{
  const std::span<const PersistentId> elements = sort_elements(list);
  for (size_t i = 0; i < elements.size(); i++) {
    if (elements[i] == ident::kNoId) {
      why = "an element has no id";
      return false;
    }
    if (i > 0 && elements[i] == elements[i - 1]) {
      why = "two elements have the id ";
      append_hash(why, elements[i]);
      return false;
    }
  }
  if (list.elements.size() > 0) {
    out.take(std::move(list.elements));
  }
  else {
    out.lend(elements);
  }
  if (list.mentions.size() > 0) {
    sort_ids_once(list.mentions);
    if (out.size() == 0) {
      out.take(std::move(list.mentions));
    }
    else {
      out.add(std::span<const PersistentId>(list.mentions.data(), list.mentions.size()));
    }
  }
  for (const std::span<const PersistentId> &ready : list.ready_mentions) {
    out.add(ready);
  }
  return true;
}

bool list_ids(const TypeFns &fns, const Object &object, SortedIds &out, string &why)
{
  IdList list;
  fns.ids(object, list);
  return sort_ids(list, out, why);
}

} // namespace ubertopo::proc
