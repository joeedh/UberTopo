#include "ubertopo/proc/run/pair_lists.h"

#include <algorithm>
#include <bit>

namespace ubertopo::proc {

using Pair = IdBook::Pair;
using PairSpan = std::span<const Pair>;

static bool same_ids(PairSpan a, PairSpan b)
{
  return std::ranges::equal(a, b, {}, &Pair::id, &Pair::id);
}

void PairLists::add(const Vector<Pair, 1> &pairs)
{
  const PairSpan list(pairs.data(), pairs.size());
  if (list.empty()) {
    return;
  }
  /* A table and its columns have books of their own, mostly with the same ids. The first book counts for all of them. */
  for (const PairSpan &known : lists_) {
    if (same_ids(known, list)) {
      return;
    }
  }
  lists_.append(list);
}

/* The place of the pair with the id @p id, or the size of the list. Ids are hashes, so the first bits of one say about
 * where it is. From there the steps double, so ids that aren't spread evenly only take a little longer. */
static size_t find_pair(PairSpan list, const PersistentId &id)
{
  const size_t size = list.size();
  size_t from = size_t((id.hi >> 32) * uint64_t(size) >> 32), until = from;
  if (list[from].id < id) {
    for (size_t step = 1; until < size && list[until].id < id; step *= 2) {
      from = until + 1;
      until += step;
    }
    until = std::min(until, size);
  }
  else {
    for (size_t step = 1; from > 0 && !(list[from].id < id); step *= 2) {
      until = from;
      from -= std::min(step, from);
    }
  }
  const auto at = std::lower_bound(list.begin() + from, list.begin() + std::min(until + 1, size), id,
                                   [](const Pair &p, const PersistentId &one) { return p.id < one; });
  return at != list.end() && at->id == id ? size_t(at - list.begin()) : size;
}

/* Says quickly of most ids that no list has them. The first bits of an id are a place among 8 to 16 bits for each pair,
 * and the bits of the ids that have a pair are set. Most inner ids have none, and finding that out in the list itself
 * takes far longer. */
class MaybeThere {
public:
  explicit MaybeThere(size_t ids) : shift_(64 - (std::bit_width(ids) + 3))
  {
    bits_.resize((size_t(1) << (64 - shift_)) / 64 + 1);
  }
  void add(const PersistentId &id)
  {
    const uint64_t at = id.hi >> shift_;
    bits_.data()[at / 64] |= uint64_t(1) << (at % 64);
  }
  bool operator()(const PersistentId &id) const
  {
    const uint64_t at = id.hi >> shift_;
    return bits_.data()[at / 64] >> (at % 64) & 1;
  }

private:
  int shift_;
  Vector<uint64_t> bits_;
};

void PairLists::collect(std::span<const PersistentId> ids, Vector<Pair, 1> &out) const
{
  if (lists_.size() == 0) {
    return;
  }
  /* what is taken from a list, and how far the search for the ids has come in it */
  struct Reading {
    PairSpan list;
    Vector<uint8_t, 1> taken;
    size_t at = 0;
  };
  Vector<Reading, 4> readings;
  size_t pairs = 0;
  for (const PairSpan &list : lists_) {
    pairs += list.size();
    Reading r;
    r.list = list;
    r.taken.resize(list.size());
    readings.append(std::move(r));
  }
  MaybeThere maybe(pairs);
  for (const PairSpan &list : lists_) {
    for (const Pair &p : list) {
      maybe.add(p.id);
    }
  }
  size_t count = 0;
  /* true if the pair is new, and then its inner id has to be looked up */
  const auto take = [&](Reading &r, size_t at) {
    const bool fresh = !r.taken[int(at)];
    r.taken[int(at)] = 1;
    count += fresh;
    return fresh;
  };
  const auto take_inner = [&](const Pair *pair) {
    while (pair) {
      const PersistentId id = pair->inner;
      pair = nullptr;
      if (!maybe(id)) {
        return;
      }
      for (Reading &r : readings) {
        const size_t at = find_pair(r.list, id);
        if (at < r.list.size()) {
          pair = take(r, at) ? &r.list[at] : nullptr;
          break;
        }
      }
    }
  };
  for (const PersistentId &id : ids) {
    for (Reading &r : readings) {
      const Pair *list = r.list.data();
      while (r.at < r.list.size() && list[r.at].id < id) {
        r.at++;
      }
      if (r.at < r.list.size() && list[r.at].id == id) {
        if (take(r, r.at)) {
          take_inner(&list[r.at]);
        }
        break;
      }
    }
  }

  out.reserve_exact(count);
  if (readings.size() == 1 && count == readings[0].list.size()) {
    out.concat(readings[0].list);
    return;
  }
  /* no two of the lists have an id that was taken from both */
  for (Reading &r : readings) {
    r.at = 0;
  }
  while (out.size() < count) {
    Reading *next = nullptr;
    for (Reading &r : readings) {
      while (r.at < r.list.size() && !r.taken[int(r.at)]) {
        r.at++;
      }
      if (r.at < r.list.size() && (!next || r.list[r.at].id < next->list[next->at].id)) {
        next = &r;
      }
    }
    out.append(next->list[next->at++]);
  }
}

Vector<Pair, 1> merge_pairs(Vector<Pair, 1> a, Vector<Pair, 1> b)
{
  if (a.size() == 0 || b.size() == 0) {
    return a.size() > 0 ? std::move(a) : std::move(b);
  }
  Vector<Pair, 1> out;
  out.reserve_exact(a.size() + b.size());
  const Pair *x = a.data(), *x_end = x + a.size();
  const Pair *y = b.data(), *y_end = y + b.size();
  while (x != x_end || y != y_end) {
    const bool first = y == y_end || (x != x_end && !(y->id < x->id));
    if (first && y != y_end && x->id == y->id) {
      y++;
    }
    out.append(first ? *x++ : *y++);
  }
  return out;
}

} // namespace ubertopo::proc
