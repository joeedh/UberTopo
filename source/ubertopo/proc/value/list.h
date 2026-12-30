#pragma once

/* Lists of records: a road's widths or the corners of a profile as one parameter (PD-010;
 * docs/plans/2026-12-23-evaluator-core/lists.md).
 *
 * A record has fields, which are literals: no list inside a list (PD-014) and no `Ref` (DEC-025). A
 * list is a counted object that nobody changes, so parameters and links share it. It has no ids. */

#include "ubertopo/proc/value/value.h"

namespace ubertopo::proc {

/** Entries in a list, also in one that was joined from two. */
inline constexpr int kMaxListEntries = 65536;

/** What an enum's item or a list's field was called in older versions. Saved documents get the present name when they
 * are read (dcc/proc/migrations.h). An item that was removed has the one that replaces it here. */
struct FormerName {
  string old;
  /** One of today. If it is renamed again, this entry changes too, so there are no chains. */
  string now;
};

struct FieldDef {
  string name;
  /** One with literals. */
  TypeId type = kNoType;
  /** What a new entry has; without a type, the type's zero. The text never relies on it. */
  Value default_value;
};

/** What OpTable::add_list() takes. */
struct ListDef {
  /** The type's name, such as `corner`. */
  string name;
  /** At least one. The names are identifiers, and not `length`, `active` or `before`. */
  Vector<FieldDef> fields;
  /** The field that identifies an entry, an int or a string; or empty. */
  string key;
  /** That of the op `NAME.add`, whose inputs and parameters are the fields: a change of a field raises it by one. */
  uint32_t version = 1;
  /** Fields that had another name. They count for the op `NAME.add` too. */
  Vector<FormerName> former{};
};

/** A list type as its lists see it. OpTable::add_list() makes it, once: a list belongs to a type if it
 * points to the same object. Copies of a table share it. */
class ListType : public Object {
public:
  struct Field {
    string name;
    TypeId type = kNoType;
    TypeKind kind = TypeKind::Float;
    /** Enum: the names of its items. */
    Vector<string> items;
    Value default_value;
    /** Where an entry has it, among its whole numbers, floats or strings. */
    int at = 0;
  };
  string name;
  Vector<Field> fields;
  /** Index of the key's field, or -1. */
  int key = -1;
  /** List::hash() of a list without entries. */
  Hash128 empty_hash;
  /** How many of each an entry has. */
  int wholes = 0;
  int floats = 0;
  int strings = 0;
};
using ListTypePtr = Shared<const ListType>;

/** Fields are read by entry and by index in ListType::fields. */
class List : public Object {
public:
  const ListType &type() const
  {
    return *type_;
  }
  int size() const
  {
    return size_;
  }
  bool boolean(int entry, int field) const
  {
    return whole(entry, field) != 0;
  }
  /** Of an int. Of an enum, the item's index. */
  int64_t whole(int entry, int field) const
  {
    return wholes_[entry * type_->wholes + type_->fields[field].at];
  }
  /** Of a float, or component @p c of a vector. */
  double number(int entry, int field, int c = 0) const
  {
    return floats_[entry * type_->floats + type_->fields[field].at + c];
  }
  const string &text(int entry, int field) const
  {
    return strings_[entry * type_->strings + type_->fields[field].at];
  }
  /** A copy, for any type. */
  Value value(int entry, int field) const;

  /** Whether the entry has a key: 0 and the empty string are none. */
  bool has_key(int entry) const;
  /** Over the type's name, the names of the fields and the values. */
  Hash128 hash() const
  {
    return hash_;
  }
  /** An estimate of the memory it takes. */
  int64_t bytes() const;
  /** What a value that was added to it had wrong. */
  ValueFault fault() const
  {
    return fault_;
  }

private:
  friend class ListBuilder;
  explicit List(ListTypePtr type) : type_(std::move(type)) {}

  ListTypePtr type_;
  int size_ = 0;
  ValueFault fault_ = ValueFault::Ok;
  Hash128 hash_;
  Vector<int64_t, 1> wholes_;
  Vector<double, 1> floats_;
  Vector<string, 1> strings_;
};
using ListPtr = Shared<const List>;

/** Makes a list. A value that can't be in it is remembered as the list's fault, and entries over the
 * limit aren't stored. */
class ListBuilder {
public:
  explicit ListBuilder(ListTypePtr type) : list_(std::move(type)) {}

  int size() const
  {
    return list_.size_;
  }
  /** Adds an entry. @p values has one of its type for each field. */
  void append(const Value *values);
  /** Adds the entries of a list of the same type. */
  void append(const List &list);
  /** The builder can't be used after it. */
  ListPtr finish();

private:
  void fault(ValueFault f)
  {
    if (list_.fault_ == ValueFault::Ok) {
      list_.fault_ = f;
    }
  }
  bool full();
  List list_;
};

/** Value::object or Datum::object() of a list type: null for the empty list. */
inline const List *as_list(const Object *object)
{
  return static_cast<const List *>(object);
}
inline Value list_value(TypeId type, ObjectPtr list)
{
  Value v;
  v.type = type;
  v.object = std::move(list);
  return v;
}
inline Value list_value(TypeId type, const ListPtr &list)
{
  return list_value(type, ObjectPtr(list.get()));
}

/** Says what the fault is, for a message. */
const char *list_fault_text(ValueFault fault);

/** Gives every entry a name to make ids from: a hash of its key, or of its place if it has none. A key
 * and a place never give the same one. Fails if the list has a fault or if two entries have one key,
 * and names both, from 0. */
bool name_entries(const List &list, Vector<PersistentId> &out, string &why);

/** Fills in where the fields are and the empty list's hash, once everything else is there. */
void finish_list_type(ListType &type);

/** For TypeDef::fns. A list isn't part of a state, so write() writes nothing and read() fails. */
TypeFns list_fns();

class OpCall;
/** The function of the op `NAME.add`: the list of the input `before`, and one entry more. */
void add_list_entry(OpCall &call);

} // namespace ubertopo::proc
