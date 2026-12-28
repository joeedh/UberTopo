#pragma once

/* The rule for element ids (docs/plans/2026-12-23-bridge-spike.md, section 3.5).
 *
 * Every id has a level, the depth of the group that made it. Inside a group its ids don't say which
 * instance they are from, so equal instances give equal values and can share cached results.
 * - A node at depth d makes ids H(d, NodeId, what the op adds), of level d.
 * - Leaving a group at depth d through group node g, an id of level d is completed: it becomes
 *   H(g, id), of level d - 1. Other ids stay.
 * - Entering a group at depth d through g, an id of level d - 1 that g completed gets its inner id
 *   back. So an element that leaves a group and returns has the id it was made with. */

#include "ubertopo/proc/run/sorted_ids.h"
#include "ubertopo/proc/value/datum.h"

namespace ubertopo::proc {

/** Parts of the rule and of the cache key, which a test turns off to show that they are needed. */
struct RuleSwitches {
  bool depth_in_id = true;
  bool complete = true;
  bool change_back = true;
  /** State is read back with the levels and pairs of its ids. */
  bool levels_in_state = true;
  bool node_in_key = true;
  bool depth_in_key = true;
  bool levels_in_hash = true;
};

/** The id that @p id gets when group node @p node completes it. */
PersistentId complete_id(int64_t node, PersistentId id);

struct RenameCount {
  /** Values whose content was made again. */
  int64_t values = 0;
  int64_t completed = 0;
  int64_t changed_back = 0;
};

/** @p v as it is outside the group that it is in, whose node there is @p node. Fails if two ids
 * would become equal, or if the type can't rename the value. */
bool leave_group(const OpTable &table, const RuleSwitches &rule, const Datum &v, int64_t node, Datum &out,
                 RenameCount &count, string &why);
/** @p v as it is inside the definition that group node @p node stands for. */
bool enter_group(const OpTable &table, const RuleSwitches &rule, const Datum &v, int64_t node, Datum &out,
                 RenameCount &count, string &why);

/** Finds the level of each id in what an op gave. The ids of the inputs and those of each output are sorted, so it goes
 * through all lists side by side. */
class OutputBook {
public:
  /** @p made are the ids the op made, at level @p depth; @p document those of its snapshots, at -1. @p inputs and
   * @p made have to stay as long as this does. */
  OutputBook(const OpTable &table, const RuleSwitches &rule, int depth, const Vector<Datum, 4> &inputs,
             const Vector<PersistentId> &made, const Vector<PersistentId> &document);

  /** Fails if two elements have one id, or if an id is neither from an input nor made by the op. */
  bool give(TypeId type, ObjectPtr object, int64_t max_ids, Datum &out, string &why);

private:
  /* Where an id of an output can be from. */
  struct Source {
    SortedIds ids;
    /* The level of all ids but those that the book has at others. */
    int level = 0;
    /* Null for ids that the op made and for those of the document. */
    const IdBook *book = nullptr;
  };
  class Reader;
  void add_input(const Datum &in);
  void sort_made(const IdList &output, const ObjectPtr &object);

  const OpTable &table_;
  const RuleSwitches &rule_;
  int depth_;
  const Vector<PersistentId> &made_;
  /* In the order of the inputs, which counts where they disagree about a level. */
  Vector<Source, 4> inputs_;
  /* Those of the inputs that have pairs. */
  Vector<const IdBook *, 4> books_with_pairs_;
  /* Has the ids of made_ once the first output is there. */
  Source made_source_;
  bool made_is_sorted_ = false;
  /* The output that made_source_ has its list from, if any. */
  ObjectPtr made_holder_;
  Source document_;
};

/** A value read back from a saved state: checks that @p book fits @p object. */
bool check_book(const OpTable &table, TypeId type, const Object &object, const IdBook &book, bool &has_ids,
                string &why);

} // namespace ubertopo::proc
