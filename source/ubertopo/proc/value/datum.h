#pragma once

/* A value on its way between nodes: a literal, or an object with a book that says which group each of
 * its ids belongs to (proc/run/ids.h). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** Where a value's ids come from. An id's level is the depth of the group that made it: 0 for the
 * root, -1 for an id from the document. */
struct IdBook {
  struct Level {
    PersistentId id;
    int level = 0;
  };
  /** A completed id, the group node that completed it, and the id it had inside that group. */
  struct Pair {
    PersistentId id;
    int64_t node = 0;
    PersistentId inner;
  };
  /** Of the definition the value is in. Ids that aren't in `others` have this level. */
  int depth = 0;
  /** By id. */
  Vector<Level, 1> others;
  /** By id. For each id in the value that a group completed, and for the inner id if that was
   * completed too, and so on. */
  Vector<Pair, 1> pairs;

  int level(PersistentId id) const;
  const Pair *pair(PersistentId id) const;
};

/** A value, or `none`. Never changes, so copies share it. */
class Datum {
public:
  Datum() = default;
  /** @p v is a literal, a snapshot, a list or a grid, or `none`. Lists and grids aren't copied, and a
   * grid isn't read: the value has its hash. */
  Datum(const OpTable &table, const Value &v);
  /** @p with_levels is false only in tests (RuleSwitches). */
  Datum(const OpTable &table, TypeId type, ObjectPtr object, IdBook book, bool has_ids, bool with_levels = true);

  bool is_none() const
  {
    return !d_;
  }
  TypeId type() const
  {
    return d_ ? d_->type : kNoType;
  }
  /** Of a type with literals, or of a parameter; `none` otherwise. */
  const Value &value() const;
  /** Of an opaque type, a Ref, or a list that a node gave; null otherwise. */
  const Object *object() const
  {
    return d_ ? d_->object.get() : nullptr;
  }
  ObjectPtr shared_object() const
  {
    return d_ ? d_->object : ObjectPtr();
  }
  const IdBook &book() const;
  /** object(), or what a list or a grid among the literals holds; or null. */
  const Object *held_object() const
  {
    const Object *own = object();
    return own || !d_ ? own : d_->value.object.get();
  }
  /** The same for all copies of a value, and for no other one while one of them is there. */
  const void *identity() const
  {
    return d_.get();
  }
  /** An estimate of the memory it takes with its string, rows and book, and without held_object(). */
  int64_t own_bytes() const;
  /** The same memory as a part, for a type that holds a Datum (TypeFns::parts): copies of a value share it. Not for
   * `none`. */
  Part own_part() const
  {
    return Part{d_.get(), data_bytes};
  }
  bool has_ids() const
  {
    return d_ && d_->has_ids;
  }
  /** Of the type and the content, ids included. The bits of a number count, so -0 isn't 0. */
  Hash128 content_hash() const
  {
    return d_ ? d_->content : Hash128();
  }
  /** Of the content and the levels of its ids. Null for `none`. */
  Hash128 hash() const
  {
    return d_ ? d_->hash : Hash128();
  }

private:
  struct Data : Object {
    TypeId type = kNoType;
    Value value;
    ObjectPtr object;
    IdBook book;
    bool has_ids = false;
    Hash128 content;
    Hash128 hash;
  };
  static int64_t data_bytes(const Object &data);
  Shared<const Data> d_;
};

} // namespace ubertopo::proc
