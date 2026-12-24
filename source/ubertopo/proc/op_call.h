#pragma once

/* What the function of an op gets and gives. */

#include "ubertopo/proc/datum.h"
#include "ubertopo/proc/grid.h"

namespace ubertopo::proc {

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
 * output or calls fail(). Equal inputs and parameters have to give equal outputs, as results are
 * cached: it may not look at a clock, a file or anything it changed itself.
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
   * (-1: there is none). Two entries with one key, or too many entries, are an error: the result is
   * then false, and the function has to return. */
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
  /** Ids a value may have (RunLimits). An op that can make far more should fail before it does. */
  int64_t max_ids() const
  {
    return max_ids_;
  }

private:
  friend class Runner;
  friend void add_list_entry(OpCall &call);
  Records join_records(const ListTypePtr &type, const List *own, int before);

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
  bool failed_ = false;
  string message_;
  int blamed_ = -1;
};

} // namespace ubertopo::proc
