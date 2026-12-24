/* series, series.each, NAME.rows, attr.get, attr.set, attr.remove, attr.join and filter. All are exact: they count, hash and
 * copy. */

#include "ubertopo/proc/nodes/collection_ops.h"
#include "ubertopo/proc/nodes/column_call.h"

#include <algorithm>
#include <limits>

namespace ubertopo::proc {

constexpr int64_t kMost = std::numeric_limits<int64_t>::max();

/* Before anything is allocated for the rows. */
static bool check_row_count(OpCall &call, int64_t rows)
{
  const int64_t most = std::min<int64_t>(call.max_ids(), kMaxRows);
  if (rows <= most) {
    return true;
  }
  string message = op_says(call);
  append(message, "more than ");
  append_int(message, most);
  append(message, " rows");
  call.fail(std::move(message));
  return false;
}

/* ---- Ops that make rows ---- */

static void series(OpCall &call)
{
  const int64_t first = call.input(0).value().i, count = call.input(1).value().i;
  string message = op_says(call);
  if (count < 0) {
    append(message, "the count is ");
    append_int(message, count);
    return call.fail(std::move(message), 1);
  }
  if (count > 0 && first > kMost - (count - 1)) {
    append(message, "the last number is beyond 64 bits");
    return call.fail(std::move(message), 0);
  }
  if (!check_row_count(call, count)) {
    return;
  }
  const int rows = int(count);
  Rows made(rows);
  CellsBuilder numbers(CellType::Int, rows);
  for (int i = 0; i < rows; i++) {
    const int64_t number = first + i;
    made.add(call.make_id(number), ident::derive(ident::tag::ProcDraw, "number", number));
    numbers.add_int(number);
  }
  string why;
  Collection out(std::move(made));
  out.set("number", numbers.finish(why));
  call.give(0, make_object(std::move(out)));
}

static void series_each(OpCall &call)
{
  constexpr int kParents = 0, kFirst = 1, kCounts = 2;
  const Collection &parents = call.object<Collection>(kParents);
  const int64_t first = call.input(kFirst).value().i;
  RowMap map;
  if (!needs_type(call, kCounts, CellType::Int) ||
      !match_column(call, *parents.ids(), kParents, kCounts, false, map))
  {
    return;
  }
  const Cells &counts = call.object<ColumnValues>(kCounts).cells();
  int64_t rows = 0;
  for (int p = 0; p < parents.size(); p++) {
    const int64_t count = counts.whole(map[p]);
    if (count < 0) {
      string what("has the count ");
      append_int(what, count);
      return fail_row(call, *parents.ids(), p, view(what), kCounts);
    }
    if (count > 0 && first > kMost - (count - 1)) {
      return fail_row(call, *parents.ids(), p, "gets a number beyond 64 bits", kFirst);
    }
    rows = count > kMost - rows ? kMost : rows + count;
  }
  if (!check_row_count(call, rows)) {
    return;
  }
  Rows made{int(rows)};
  CellsBuilder parent(CellType::Ref, int(rows)), numbers(CellType::Int, int(rows));
  for (int p = 0; p < parents.size(); p++) {
    const PersistentId id = (*parents.ids())[p];
    const Hash128 key = (*parents.draw_keys())[p];
    for (int64_t i = 0; i < counts.whole(map[p]); i++) {
      const int64_t number = first + i;
      made.add(call.make_id(id, number), ident::derive(ident::tag::ProcDraw, "each", key, number));
      parent.add_ref(id);
      numbers.add_int(number);
    }
  }
  string why;
  Collection out(std::move(made));
  out.set("parent", parent.finish(why));
  out.set("number", numbers.finish(why));
  call.give(0, make_object(std::move(out)));
}

static CellType field_cells(TypeKind kind)
{
  switch (kind) {
  case TypeKind::Bool:
    return CellType::Bool;
  case TypeKind::Int:
    return CellType::Int;
  case TypeKind::Float:
    return CellType::Float;
  case TypeKind::Vec2:
    return CellType::Vec2;
  case TypeKind::Vec3:
    return CellType::Vec3;
  case TypeKind::Vec4:
    return CellType::Vec4;
  default:
    return CellType::String; /* also of an enum: the name of its item */
  }
}

/* A field of all entries. */
static CellsPtr field_column(const List &list, int field, string &why)
{
  const ListType::Field &f = list.type().fields[field];
  CellsBuilder b(field_cells(f.kind), list.size());
  for (int e = 0; e < list.size(); e++) {
    if (f.kind == TypeKind::Enum) {
      b.add_text(view(f.items[int(list.whole(e, field))]));
    }
    else if (f.kind == TypeKind::String) {
      b.add_text(view(list.text(e, field)));
    }
    else if (f.kind == TypeKind::Bool) {
      b.add_bool(list.boolean(e, field));
    }
    else if (f.kind == TypeKind::Int) {
      b.add_int(list.whole(e, field));
    }
    else {
      double v[4] = {};
      for (int c = 0; c < components(f.kind); c++) {
        v[c] = list.number(e, field, c);
      }
      b.add_vector(v);
    }
  }
  return b.finish(why);
}

/* NAME.rows */
static void list_rows(OpCall &call)
{
  const Records records = call.records(0, 0);
  if (!records) {
    return;
  }
  Rows made(records.size());
  for (const PersistentId &name : records.names) {
    made.add(call.make_id(name), ident::derive(ident::tag::ProcDraw, "entry", name));
  }
  Collection out(std::move(made));
  for (int i = 0; i < int(records.list->type().fields.size()); i++) {
    string why;
    CellsPtr cells = field_column(*records.list, i, why);
    if (!cells) {
      return call.fail(op_says(call) + why);
    }
    out.set(view(records.list->type().fields[i].name), std::move(cells));
  }
  call.give(0, make_object(std::move(out)));
}

/* ---- Columns of a collection ---- */

/* It names the columns that there are. */
static void fail_no_column(OpCall &call, int input, std::string_view name)
{
  constexpr int kMostNames = 20;
  const Collection &items = call.object<Collection>(input);
  string message = op_says(call);
  append(message, view(call.op().inputs[input].name));
  append(message, " has no column ");
  append_excerpt(message, name);
  const int count = int(items.columns().size());
  append(message, count == 0 ? ", as it has none" : "; it has ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(message, i == 0 ? "" : ", ");
    append_excerpt(message, view(items.columns()[i].name));
  }
  if (count > kMostNames) {
    append(message, " and ");
    append_int(message, count - kMostNames);
    append(message, " more");
  }
  call.fail(std::move(message), input);
}

static void attr_get(OpCall &call)
{
  const Collection &items = call.object<Collection>(0);
  const std::string_view name = view(call.param(0).s);
  const Cells *cells = items.find(name);
  if (!cells) {
    return fail_no_column(call, 0, name);
  }
  give_column(call, 0, items.ids(), CellsPtr(cells));
}

static void attr_set(OpCall &call)
{
  Collection out = call.object<Collection>(0);
  RowMap map;
  if (!match_column(call, *out.ids(), 0, 1, false, map)) {
    return;
  }
  string why;
  CellsPtr cells = take_rows(call.object<ColumnValues>(1).shared_cells(), map, why);
  if (!cells) {
    return call.fail(op_says(call) + why, 1);
  }
  out.set(view(call.param(0).s), std::move(cells));
  call.give(0, make_object(std::move(out)));
}

static void attr_remove(OpCall &call)
{
  constexpr int kItems = 0, kBefore = 1;
  const Records names = call.records(0, kBefore);
  if (!names) {
    return;
  }
  const Collection &items = call.object<Collection>(kItems);
  Collection out = items;
  for (int i = 0; i < names.size(); i++) {
    const std::string_view name = view(names.list->text(i, 0));
    if (out.remove(name)) {
      continue;
    }
    if (!items.find(name)) {
      return fail_no_column(call, kItems, name);
    }
    /* records() finds other names that are there twice, but an empty one is no key */
    return call.fail(op_says(call) + "the empty name is there twice", call.given(kBefore) ? kBefore : -1);
  }
  call.give(0, make_object(std::move(out)));
}

static void attr_join(OpCall &call)
{
  constexpr int kItems = 0, kFrom = 1;
  Collection out = call.object<Collection>(kItems);
  const Collection &from = call.object<Collection>(kFrom);
  const std::string_view by = view(call.param(0).s), prefix = view(call.param(1).s);
  const Cells *refs = out.find(by);
  if (!refs) {
    return fail_no_column(call, kItems, by);
  }
  string message = op_says(call);
  if (refs->type() != CellType::Ref) {
    append(message, "the column ");
    append_excerpt(message, by);
    append(message, " has values of the type ");
    append(message, cell_type_name(refs->type()));
    append(message, ", not ref");
    return call.fail(std::move(message), kItems);
  }
  Vector<string> names;
  for (const Collection::Column &c : from.columns()) {
    names.append(make_string(prefix) + c.name);
    if (out.find(view(names.last()))) {
      append(message, "items has a column ");
      append_excerpt(message, view(names.last()));
      append(message, " already");
      return call.fail(std::move(message), kItems);
    }
  }
  const RowMap map = match_rows(*refs->refs(), *from.ids());
  if (map.missing >= 0) {
    const bool null = (*refs->refs())[map.missing] == ident::kNoId;
    string what(null ? "has no ref in " : "names a row that from doesn't have, in ");
    append_excerpt(what, by);
    return fail_row(call, *out.ids(), map.missing, view(what), kItems);
  }
  for (int i = 0; i < int(names.size()); i++) {
    string why;
    CellsPtr cells = take_rows(from.columns()[i].cells, map, why);
    if (!cells) {
      return call.fail(op_says(call) + why, kFrom);
    }
    out.set(view(names[i]), std::move(cells));
  }
  call.give(0, make_object(std::move(out)));
}

static void filter(OpCall &call)
{
  const Collection &items = call.object<Collection>(0);
  RowMap map;
  if (!needs_type(call, 1, CellType::Bool) || !match_column(call, *items.ids(), 0, 1, false, map)) {
    return;
  }
  const Cells &flags = call.object<ColumnValues>(1).cells();
  Vector<int, 1> sides[2];
  for (int row = 0; row < items.size(); row++) {
    sides[flags.boolean(map[row]) ? 0 : 1].append(row);
  }
  for (int side = 0; side < 2; side++) {
    call.give(side, make_object(items.some_rows(sides[side])));
  }
}

/* ---- The table ---- */

static bool add(OpTable &table, const char *name, Vector<InputDef> inputs, Vector<OutputDef> outputs,
                std::initializer_list<const char *> names, OpFn fn, string &why)
{
  OpDef op;
  op.name = name;
  op.inputs = std::move(inputs);
  op.outputs = std::move(outputs);
  for (const char *param : names) {
    op.params.append(ParamDef{param, kString, true, Value()});
  }
  op.fn = fn;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

/* The op, and the list type of its names. */
static bool add_attr_remove(OpTable &table, string &why)
{
  ListDef def;
  def.name = kColumnNameType;
  def.fields.append(FieldDef{"name", kString, Value()});
  def.key = "name";
  const TypeId names = table.add_list(std::move(def), why), coll = table.find_type(kCollType);
  if (names < 0) {
    return false;
  }
  OpDef op;
  op.name = "attr.remove";
  op.inputs.append(InputDef{"items", coll, false, Value()});
  op.inputs.append(InputDef{"before", names, true, Value()});
  op.outputs.append(OutputDef{"items", coll});
  op.params.append(ParamDef{"names", names, false, Value()});
  op.fn = attr_remove;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_collection_ops(OpTable &table, string &why)
{
  if (!add_collection_types(table, why)) {
    return false;
  }
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  auto in = [](const char *name, TypeId type) { return InputDef{name, type, false, Value()}; };
  return add(table, "series", {in("first", kInt), in("count", kInt)}, {{"items", coll}}, {}, series, why) &&
         add(table, "series.each", {in("parents", coll), in("first", kInt), in("counts", column)}, {{"items", coll}}, {},
             series_each, why) &&
         add(table, "attr.get", {in("items", coll)}, {{"values", column}}, {"name"}, attr_get, why) &&
         add(table, "attr.set", {in("items", coll), in("values", column)}, {{"items", coll}}, {"name"}, attr_set, why) &&
         add(table, "attr.join", {in("items", coll), in("from", coll)}, {{"items", coll}}, {"by", "prefix"}, attr_join,
             why) &&
         add(table, "filter", {in("items", coll), in("flags", column)}, {{"match", coll}, {"rest", coll}}, {}, filter,
             why) &&
         add_vector_ops(table, why) && add_column_ops(table, why) && add_random_pick(table, why) &&
         add_attr_remove(table, why);
}

int add_list_rows(OpTable &table, TypeId list, string &why)
{
  const TypeDef *type = table.type(list);
  const TypeId coll = table.find_type(kCollType);
  if (!type || type->kind != TypeKind::List || coll == kNoType) {
    why = coll == kNoType ? "NAME.rows needs the type coll in the table first" : "only a list type has an op NAME.rows";
    return -1;
  }
  OpDef op;
  op.name = type->name + ".rows";
  op.inputs.append(InputDef{"before", list, true, Value()});
  op.outputs.append(OutputDef{"items", coll});
  op.params.append(ParamDef{"items", list, false, Value()});
  op.fn = list_rows;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why);
}

} // namespace ubertopo::proc
