#pragma once

/* What the function of an op gets and gives. */

#include "ubertopo/proc/datum.h"

namespace ubertopo::proc {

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
  /** Of an opaque or Ref input that is given. @p T is the class its type's ops make. */
  template <typename T> const T &object(int input) const
  {
    return static_cast<const T &>(*inputs_[input].object());
  }
  /** By index in OpDef::params, both kinds. */
  const Value &param(int i) const
  {
    return *params_[i];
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

  /** The run ends with this error. @p input is the one that is to blame, if any: the error then
   * names the node its value is from. */
  void fail(string message, int input = -1)
  {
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
  struct Given {
    Value value;
    ObjectPtr object;
    bool set = false;
  };
  Vector<Datum, 4> inputs_;
  Vector<const Value *> params_;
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
