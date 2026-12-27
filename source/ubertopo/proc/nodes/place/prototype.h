#pragma once

/* Prototypes: finished parts, such as a pole, that can be placed many times
 * (docs/plans/2026-12-24-placement-record/prototypes.md). A prototype holds a value of an opaque type, such as a body,
 * and its connectors: named places where other parts can be attached.
 *
 * The ids inside are sealed. The type `proto` lists none of them, so a prototype goes through any number of groups as
 * the same object. They aren't unique outside: an element is named by the pair (instance id, inner id), and never by
 * the inner id alone. No op gives the content back. */

#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/proc/value/datum.h"

namespace ubertopo::proc {

inline constexpr const char *kProtoType = "proto";
/** The list type of proto.make.TYPE: the strings `name`, which is the key, and `kind`, and the vectors `at`, `x` and
 * `z`. */
inline constexpr const char *kConnectorType = "connector";

/** A place on a part where another part can be attached. */
struct Connector {
  /** Not empty. */
  string name;
  /** For choosing several at once, such as `insulator`. Can be empty. */
  string kind;
  /** In the part's own space. Its z direction points out of the part. */
  Frame frame;
};

/** The value of the type `proto`. */
class Prototype : public Object {
public:
  /** @p content is a value of a type that add_prototypes() takes. The names of @p connectors are different and not
   * empty; they can have any order. */
  Prototype(const OpTable &table, Datum content, Vector<Connector, 1> connectors);

  /** With the levels and pairs of its ids, as they were where the prototype was made. Without ids its depth is 0. */
  const Datum &content() const
  {
    return content_;
  }
  /** The name of the content's type. */
  const string &type_name() const
  {
    return type_name_;
  }
  /** The functions of the content's type. */
  const TypeFns &content_fns() const
  {
    return fns_;
  }
  /** By name, as bytes compare. */
  const Vector<Connector, 1> &connectors() const
  {
    return connectors_;
  }
  /** Null if there is none with that name. */
  const Connector *find(std::string_view name) const;
  /** Over the content's type, the content with the levels of its ids, and the connectors. */
  Hash128 hash() const
  {
    return hash_;
  }
  /** Whether the content has levels or pairs. Their memory is a part then, because other prototypes with this content
   * and the value it came from can share it. */
  bool has_book() const
  {
    return content_.book().others.size() > 0 || content_.book().pairs.size() > 0;
  }
  /** Without its parts. */
  int64_t bytes() const;

private:
  Datum content_;
  string type_name_;
  TypeFns fns_;
  Vector<Connector, 1> connectors_;
  Hash128 hash_;
};

inline const Prototype &as_prototype(const Object &v)
{
  return static_cast<const Prototype &>(v);
}
/** Of a column of prototypes. */
inline const Prototype &prototype_in(const Cells &cells, int row)
{
  return as_prototype(*cells.prototypes()[cells.place(row)]);
}

/** It lists no ids. Its parts are the content, with the parts that the content has, and has_book()'s. */
TypeFns proto_fns();

/** Adds the types `proto` and `connector`, and the ops connector.add, proto.entry, column.lookup and switch.proto. The
 * table needs the type `coll` first (add_collection_ops()). */
bool add_prototype_ops(OpTable &table, string &why);

/** Adds the op `proto.make.TYPE`, so that values of the type can be prototypes. Returns its index, or -1 with a reason.
 * Refused: a type that isn't opaque or has no functions, and `coll`, `column`, `proto` and `assembly`, which can hold
 * prototypes themselves. A type of the host's own that holds prototypes isn't noticed and must not be given. */
int add_prototypes(OpTable &table, TypeId type, string &why);

} // namespace ubertopo::proc
