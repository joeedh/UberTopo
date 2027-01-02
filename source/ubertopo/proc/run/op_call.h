#pragma once

/* What the function of an op gets and gives. */

#include "ubertopo/proc/graph/partial_mesh.h"
#include "ubertopo/proc/value/datum.h"
#include "ubertopo/proc/value/grid.h"

#include "litestl/util/function.h"

#include <memory>

namespace ubertopo::proc {

class Cache;

/** The entries that an op works on (OpCall::records()). */
struct Records {
  /** Null if records() found an error, which it has reported. */
  ListPtr list;
  /** By entry: what to give OpCall::make_id() for the ids that are made from it. It follows from the
   * entry's key, so it stays when other entries come and go; without a key, from its place. */
  Vector<PersistentId> names;

  explicit operator bool() const
  {
    return bool(list);
  }
  int size() const
  {
    return list ? list->size() : 0;
  }
};

/** One call of an op. A function reads the inputs and parameters, and then either gives every
 * output or calls fail(). The evaluator caches results, so the function has to give equal outputs for
 * equal inputs and parameters. The function may not read a clock, a file or any state that it changed
 * itself. The only exception is a value that the function stored with keep(), and a stored value may
 * only save time.
 *
 * The ids in an output come from the inputs and snapshots, or from make_id(). Any other id is an
 * error. */
class OpCall {
public:
  /** Whether there is a value for an optional input. */
  bool given(int input) const
  {
    return !inputs_[input].is_none();
  }
  const Datum &input(int i) const
  {
    return inputs_[i];
  }
  /** Of a float input that is given. */
  double number(int input) const
  {
    return inputs_[input].value().f[0];
  }
  /** Of an opaque, Ref or list input that is given. @p T is the class its type's ops make. */
  template <typename T> const T &object(int input) const
  {
    return static_cast<const T &>(*inputs_[input].object());
  }
  /** By index in OpDef::params, both kinds. For a grid, see grid(). */
  const Value &param(int i) const
  {
    return *params_[i];
  }
  /** The list of a parameter, after that of the optional input @p before, which has the same type
   * (-1: there is none). Two entries with one key (or too many entries) are an error. The returned
   * Records then converts to false, and the function has to return. */
  Records records(int param, int before = -1);
  /** The samples of a grid parameter, by index in OpDef::params. Read the size here and not in param(),
   * which may have no samples. A grid that isn't given has 0 rows and 0 columns. */
  const Grid &grid(int param) const
  {
    return *grids_[param];
  }

  const OpDef &op() const
  {
    return *op_;
  }
  const OpTable &table() const
  {
    return *table_;
  }

  /** The id of an element that this node makes. @p what tells it apart from the others the node
   * makes: a number, or the ids of what it was made from. */
  template <typename... Fields> PersistentId make_id(const Fields &...what)
  {
    const PersistentId id = ident::derive(ident::tag::ProcNode, id_depth_, node_, what...);
    made_.append(id);
    return id;
  }

  /** NaN and infinity are errors. */
  void give_number(int output, double v)
  {
    Value value;
    value.type = kFloat;
    value.f[0] = v;
    give(output, std::move(value));
  }
  void give(int output, Value v)
  {
    given_[output].value = std::move(v);
    given_[output].set = true;
  }
  /** make_object(), or an input's Datum::shared_object(). */
  void give(int output, ObjectPtr v)
  {
    given_[output].object = std::move(v);
    given_[output].set = true;
  }
  /** ListBuilder::finish(), or Records::list. */
  void give(int output, const ListPtr &v)
  {
    give(output, ObjectPtr(v.get()));
  }

  /** The run ends with this error, or with the one of an earlier call. @p input is the one that is
   * to blame, if any: the error then names the node its value is from. */
  void fail(string message, int input = -1)
  {
    if (failed_) {
      return;
    }
    failed_ = true;
    message_ = std::move(message);
    blamed_ = input;
  }
  /** Whether show_partial() will call its function. For an op that has to keep something for that while it works. */
  bool wants_partial() const
  {
    return wants_partial_;
  }
  /** An op that can show what it had made when it failed calls this after each fail(). Then the error can state that
   * there is something to show. @p make fills the mesh. It is only called if the run wants partial results
   * (RunOptions::partial_results), so it may take a while, for example for another try with coarser settings. It returns
   * false if it finds nothing to show.
   *
   * Only the error gets the mesh. The cache and other nodes don't. */
  void show_partial(litestl::util::function_ref<bool(PartialMesh &mesh)> make);

  /* ---- values kept between calls ----
   *
   * For an op that makes many things in one call, of which the next call needs most again. They are entries of the
   * run's cache, so they are thrown out like results (proc/run/cache.h), and find_kept() may find nothing at any
   * time. */

  /** What a call of this op kept under @p key in this run or an earlier one, or `none`. @p kind is a word for what
   * the value is, for ops that keep several things. The op's name, version and build count too, so that no
   * other op gets it, and neither does one that has replaced this one.
   *
   * - The value may depend only on @p key. So everything that it was made from has to be in the key: numbers with all
   *   their bits, texts with their lengths, and also the ids in the value and the depth of its book.
   * - Only a finished value is kept, never a failure.
   * - Ids in the value count as made by this call only if it calls make_id() for them, whether it finds the value or
   *   not. A prototype keeps its ids to itself.
   * - Both functions are called from the thread of the run, also by an op that uses more threads inside.
   * - Without a cache, or if its limit is 0, nothing is kept. */
  Datum find_kept(std::string_view kind, const Hash128 &key);
  /** Keeps @p value for find_kept(). If there is one already, that one stays. */
  void keep(std::string_view kind, const Hash128 &key, const Datum &value);

  /** Ids a value may have (RunLimits). An op that can make far more should fail before it does. */
  int64_t max_ids() const
  {
    return max_ids_;
  }

private:
  friend class Runner;
  friend void add_list_entry(OpCall &call);
  Records join_records(const ListTypePtr &type, const List *own, int before);
  Hash128 kept_key(std::string_view kind, const Hash128 &key) const;

  struct Given {
    Value value;
    ObjectPtr object;
    bool set = false;
  };
  const OpTable *table_ = nullptr;
  const OpDef *op_ = nullptr;
  Vector<Datum, 4> inputs_;
  Vector<const Value *> params_;
  /* by parameter; null for other types */
  Vector<GridPtr, 1> grids_;
  Vector<Given, 1> given_;
  Vector<PersistentId> made_;
  int id_depth_ = 0;
  int64_t node_ = 0;
  int64_t max_ids_ = 0;
  /* null if nothing is kept */
  Cache *cache_ = nullptr;
  int64_t kept_made_ = 0;
  int64_t kept_hits_ = 0;
  bool failed_ = false;
  string message_;
  int blamed_ = -1;
  bool wants_partial_ = false;
  bool partial_available_ = false;
  std::shared_ptr<const PartialMesh> partial_;
};

} // namespace ubertopo::proc
