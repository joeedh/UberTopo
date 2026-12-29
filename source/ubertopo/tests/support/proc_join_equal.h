#pragma once

/* Pieces of a graph with attr.join_equal and assembly.table, for the tests of the two ops. */

#include "proc_prototypes.h"
#include "proc_graph_maker.h"

#include "ubertopo/proc/nodes/columns/join_equal.h"

namespace ubertopo::test {

/** The columns that have to be equal, those of `items` first. An empty second name means the same name. */
using ColumnNames = std::vector<std::pair<const char *, const char *>>;

inline Value column_pair_list(const ColumnNames &columns, const OpTable &t)
{
  const TypeId type = t.find_type(kColumnPairType);
  ListBuilder b(t.type(type)->list);
  for (const auto &[column, other] : columns) {
    const Value v[2] = {text_value(column), text_value(other)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

struct JoinOptions {
  const char *prefix = "to_", *ref = "";
  bool one_to_one = false;
  std::string before = "none";
};
/** Its first output, `match`. */
inline std::string add_equal_join(DefMaker &d, const std::string &items, const std::string &from,
                                  const ColumnNames &columns, const OpTable &t, const JoinOptions &o = {})
{
  Value one_to_one;
  one_to_one.type = kBool;
  one_to_one.b = o.one_to_one;
  return d.add("attr.join_equal", {{"items", items},
                                   {"from", from},
                                   {"before", o.before},
                                   {"one_to_one", one_to_one},
                                   {"columns", column_pair_list(columns, t)},
                                   {"prefix", o.prefix},
                                   {"ref", o.ref}});
}
/** The other output of a node that has `match`. */
inline std::string rest_of(const std::string &match)
{
  return other_output(match, "rest");
}
inline std::string add_table_of(DefMaker &d, const std::string &parts, const char *name)
{
  return d.add("assembly.table", {{"parts", parts}, {"name", text_value(name)}});
}

} // namespace ubertopo::test
