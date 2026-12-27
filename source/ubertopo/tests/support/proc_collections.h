#pragma once

/* For the tests of proc/nodes: a table with the ops on collections, a list type with a field of every type, and
 * ops that put rows in another order. */

#include "proc_bench.h"

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/compare.h"
#include "ubertopo/proc/nodes/place/frame.h"

namespace ubertopo::test {

namespace detail {

inline Collection in_reverse(const Collection &items)
{
  Vector<int, 1> rows;
  for (int i = items.size() - 1; i >= 0; i--) {
    rows.append(i);
  }
  return items.some_rows(rows);
}

/** The rows in reverse, with their ids and draw keys. */
inline void reverse_rows(OpCall &c)
{
  c.give(0, make_object(in_reverse(c.object<Collection>(0))));
}
inline void reverse_column(OpCall &c)
{
  const ColumnValues &v = c.object<ColumnValues>(0);
  Rows rows;
  for (const PersistentId &id : v.rows()->all()) {
    rows.add(id, {});
  }
  Collection items(std::move(rows));
  items.set("v", v.shared_cells());
  const Collection out = in_reverse(items);
  c.give(0, make_object(ColumnValues(out.ids(), CellsPtr(out.find("v")))));
}
/** Adds the column `next`, a ref to the row after each. The last one has none. */
inline void add_next(OpCall &c)
{
  Collection out = c.object<Collection>(0);
  CellsBuilder next(CellType::Ref, out.size());
  for (int i = 0; i < out.size(); i++) {
    next.add_ref(i + 1 < out.size() ? (*out.ids())[i + 1] : PersistentId());
  }
  string why;
  out.set("next", next.finish(why));
  c.give(0, make_object(std::move(out)));
}

/** Adds the column `self`, a ref to the row itself. */
inline void add_self(OpCall &c)
{
  Collection out = c.object<Collection>(0);
  CellsBuilder self(CellType::Ref, out.size());
  for (const PersistentId &id : out.ids()->all()) {
    self.add_ref(id);
  }
  string why;
  out.set("self", self.finish(why));
  c.give(0, make_object(std::move(out)));
}

} // namespace detail

/** The ops `t.*` and `math.*` of proc_elements.h, those on collections and frames, `cell.rows`, and
 * `x.reverse`, `x.turn` (a column), `x.next` and `x.self`. */
inline const OpTable &collection_table()
{
  static const OpTable table = [] {
    OpTable t = element_table().table;
    string why;
    UT_CHECK(add_compare_op(t, why) && add_collection_ops(t, why) && add_frame_ops(t, why));
    TypeDef color;
    color.name = "color";
    color.kind = TypeKind::Enum;
    color.items = Vector<string>{"red", "green", "blue"};
    const TypeId colors = t.add_type(color, why), coll = t.find_type(kCollType), column = t.find_type(kColumnType);
    ListDef cell;
    cell.name = "cell";
    cell.key = "key";
    const struct {
      const char *name;
      TypeId type;
    } fields[] = {{"key", kInt},  {"i", kInt},     {"j", kInt},   {"f", kFloat}, {"g", kFloat},   {"s", kString},
                  {"b", kBool},   {"v2", kVec2},   {"v3", kVec3}, {"v4", kVec4}, {"color", colors}};
    for (const auto &f : fields) {
      cell.fields.append(FieldDef{f.name, f.type, Value()});
    }
    const TypeId cells = t.add_list(cell, why);
    UT_CHECK(cells >= 0 && add_list_rows(t, cells, why) >= 0);
    UT_CHECK(t.add_switch(coll, why) >= 0 && t.add_feedback(coll, why) >= 0 && t.add_feedback(column, why) >= 0 &&
             t.add_feedback(t.find_type(kFrameType), why) >= 0);
    auto add = [&](const char *name, TypeId type, OpFn fn) {
      OpDef op = make_op(name, 1, {input("items", type)}, {{"items", type}});
      op.fn = fn;
      op.tier = OpTier::Exact;
      UT_CHECK(t.add_op(op, why) >= 0);
    };
    add("x.reverse", coll, detail::reverse_rows);
    add("x.next", coll, detail::add_next);
    add("x.self", coll, detail::add_self);
    add("x.turn", column, detail::reverse_column);
    return t;
  }();
  return table;
}

/** An entry of the list `cell`. */
struct Cell {
  int64_t key = 0, i = 0, j = 0;
  double f = 0, g = 0;
  const char *s = "";
  bool b = false;
  int color = 0;
};

inline Value cell_list(const std::vector<Cell> &cells)
{
  const OpTable &t = collection_table();
  const TypeId type = t.find_type("cell");
  ListBuilder b(t.type(type)->list);
  for (const Cell &c : cells) {
    Value v[11];
    for (int i = 0; i < 11; i++) {
      v[i].type = t.type(type)->list->fields[i].type;
    }
    v[0].i = c.key;
    v[1].i = c.i;
    v[2].i = c.j;
    v[3].f[0] = c.f;
    v[4].f[0] = c.g;
    v[5].s = c.s;
    v[6].b = c.b;
    for (int n = 0; n < 4; n++) {
      v[7].f[n] = n < 2 ? c.f + n : 0;
      v[8].f[n] = n < 3 ? c.g - n : 0;
      v[9].f[n] = c.f - n;
    }
    v[10].i = c.color;
    b.append(v);
  }
  return list_value(type, b.finish());
}

inline Value choice_list(const std::vector<std::pair<const char *, double>> &choices)
{
  const OpTable &t = collection_table();
  const TypeId type = t.find_type(kChoiceType);
  ListBuilder b(t.type(type)->list);
  for (const auto &c : choices) {
    Value v[2];
    v[0].type = kString;
    v[0].s = c.first;
    v[1] = number(c.second);
    b.append(v);
  }
  return list_value(type, b.finish());
}

/** What attr.remove takes. */
inline Value name_list(const std::vector<const char *> &names)
{
  const OpTable &t = collection_table();
  const TypeId type = t.find_type(kColumnNameType);
  ListBuilder b(t.type(type)->list);
  for (const char *name : names) {
    Value v;
    v.type = kString;
    v.s = name;
    b.append(&v);
  }
  return list_value(type, b.finish());
}

struct CollBench : Bench {
  using Kind = ValueSlot::Kind;

  CollBench()
  {
    table = &collection_table();
  }
  explicit CollBench(const std::string &defs) : CollBench()
  {
    use(graph_text(defs));
  }
  const Collection &coll(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kCollType));
    return static_cast<const Collection &>(*r.outputs[output].object());
  }
  const ColumnValues &column(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kColumnType));
    return static_cast<const ColumnValues &>(*r.outputs[output].object());
  }
};

/** The type and the values of a column, `int 1 2 3`. A ref is `-` if it is null and otherwise the place of the
 * row that it names in @p rows, or `?`. A prototype is its place in the column's list. */
inline std::string cells_text(const Cells &cells, const IdArray *rows = nullptr)
{
  string out(cell_type_name(cells.type()));
  for (int row = 0; row < cells.size(); row++) {
    out += ' ';
    switch (cells.type()) {
    case CellType::Bool:
      append(out, cells.boolean(row) ? "true" : "false");
      break;
    case CellType::Int:
      append_int(out, cells.whole(row));
      break;
    case CellType::String:
      append(out, cells.text(row));
      break;
    case CellType::Ref: {
      const PersistentId id = (*cells.refs())[row];
      const int at = rows ? rows->all().index_of(id) : -1;
      if (at >= 0) {
        append_int(out, at);
      }
      else {
        append(out, id == PersistentId() ? "-" : "?");
      }
      break;
    }
    case CellType::Prototype:
      append_int(out, cells.place(row));
      break;
    default:
      for (int c = 0; c < cell_numbers(cells.type()); c++) {
        append(out, c > 0 ? "," : "");
        append_float(out, cells.number(row, c));
      }
    }
  }
  return out.c_str();
}

/** Whether it has exactly this text. */
inline bool is_text(const std::string &got, const char *want)
{
  if (got != want) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", got.c_str(), want);
  }
  return got == want;
}

/** The names of the columns, with a space between. */
inline std::string names_text(const Collection &items)
{
  std::string out;
  for (const Collection::Column &c : items.columns()) {
    out += (out.empty() ? "" : " ") + std::string(c.name.c_str());
  }
  return out;
}

} // namespace ubertopo::test
