#pragma once

/* The ids of a value as the evaluator compares them: sorted, each once. */

#include "ubertopo/proc/value/object.h"

namespace ubertopo::proc {

/** Different ids that go up. They are its own, or a list that a value keeps in order (IdList::Ready) and that has to
 * stay as long as this does. */
class SortedIds {
public:
  std::span<const PersistentId> all() const
  {
    return lent_.data() ? lent_ : std::span<const PersistentId>(own_.data(), own_.size());
  }
  size_t size() const
  {
    return all().size();
  }
  /** Instead of what it had. */
  void lend(std::span<const PersistentId> sorted);
  /** Instead of what it had. @p sorted is in order, without an id twice. */
  void take(Vector<PersistentId> sorted);
  /** Those of @p sorted that it doesn't have yet. */
  void add(std::span<const PersistentId> sorted);

private:
  Vector<PersistentId> own_;
  std::span<const PersistentId> lent_;
};

/** All ids that a value listed. Fails if an element has no id, or if two have the same. Sorts the lists in @p list
 * that aren't in order. */
bool sort_ids(IdList &list, SortedIds &out, string &why);
/** The same for the ids that @p object lists. */
bool list_ids(const TypeFns &fns, const Object &object, SortedIds &out, string &why);

} // namespace ubertopo::proc
