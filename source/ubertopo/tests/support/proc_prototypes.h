#pragma once

/* For the tests of prototypes: a table with their ops and with `test.prototypes`. */

#include "proc_collections.h"

#include "ubertopo/proc/nodes/place/prototype.h"

namespace ubertopo::test {

/** collection_table() with the ops on prototypes, of the contents `body` and `points`. */
inline const OpTable &prototype_table()
{
  static const OpTable table = [] {
    OpTable t = collection_table();
    string why;
    UT_CHECK(add_prototype_ops(t, why) && add_prototypes(t, t.find_type("body"), why) >= 0 &&
             add_prototypes(t, t.find_type("points"), why) >= 0);
    UT_CHECK(t.add_feedback(t.find_type(kProtoType), why) >= 0 && add_test_prototypes(t, why));
    return t;
  }();
  return table;
}

inline Value text_value(const char *s)
{
  Value v;
  v.type = kString;
  v.s = s;
  return v;
}

/** An entry of the list `connector`. */
struct ConnectorEntry {
  const char *name, *kind = "";
  double at[3] = {0, 0, 0}, x[3] = {1, 0, 0}, z[3] = {0, 0, 1};
};
inline Value connector_list(const std::vector<ConnectorEntry> &entries, const OpTable &t = prototype_table())
{
  const TypeId type = t.find_type(kConnectorType);
  ListBuilder b(t.type(type)->list);
  for (const ConnectorEntry &e : entries) {
    Value v[5] = {text_value(e.name), text_value(e.kind)};
    for (int i = 0; i < 3; i++) {
      v[2 + i].type = kVec3;
      std::copy_n(i == 0 ? e.at : i == 1 ? e.x : e.z, 3, v[2 + i].f);
    }
    b.append(v);
  }
  return list_value(type, b.finish());
}

struct ProtoBench : CollBench {
  ProtoBench()
  {
    table = &prototype_table();
  }
  explicit ProtoBench(const std::string &defs) : ProtoBench()
  {
    use(graph_text(defs));
  }
  const Prototype &proto(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kProtoType));
    return as_prototype(*r.outputs[output].object());
  }
};

/** Such a value as an op gives it at the depth 0. */
template <typename T> Datum prototype_datum(const char *type, T content)
{
  return Datum(prototype_table(), prototype_table().find_type(type), make_object(std::move(content)), IdBook(), false);
}

} // namespace ubertopo::test
