#pragma once

/* Collects the pairs of ids (IdBook::Pair) that go with a value, from the books of the values it was made from. */

#include "ubertopo/proc/value/datum.h"

#include <span>

namespace ubertopo::proc {

/** The pairs of one or more books. Where two books have different pairs for an id, that of the first book counts. */
class PairLists {
public:
  /** @p pairs is a book's, and has to stay as long as this does. */
  void add(const Vector<IdBook::Pair, 1> &pairs);
  /** The pairs of @p ids, those of their inner ids, and so on: each once, by id. @p ids go up. @p out is empty. */
  void collect(std::span<const PersistentId> ids, Vector<IdBook::Pair, 1> &out) const;

private:
  /* None is empty, and none has the same ids as one before it. */
  Vector<std::span<const IdBook::Pair>, 4> lists_;
};

/** Both lists as one, by id. Of two pairs with one id, that of @p a stays. */
Vector<IdBook::Pair, 1> merge_pairs(Vector<IdBook::Pair, 1> a, Vector<IdBook::Pair, 1> b);

} // namespace ubertopo::proc
