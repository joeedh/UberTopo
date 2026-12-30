#include "ubertopo/proc/nodes/place/assembly.h"

#include "ubertopo/proc/nodes/place/joint.h"
#include "ubertopo/proc/value/bytes.h"

#include "litestl/io/bytes.h"
#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc {

/* False for a NaN. */
static bool is_near(double a, double b, double most)
{
  return std::fabs(a - b) <= most;
}

static bool same_origin(const Frame &a, const Frame &b)
{
  return is_near(a.at[0], b.at[0], kMostApart) && is_near(a.at[1], b.at[1], kMostApart) &&
         is_near(a.at[2], b.at[2], kMostApart);
}

/* Whether the direction @p axis (0: x, 2: z) of @p a is that of @p b, or the opposite one if @p sign is -1. */
static bool same_direction(const FrameMatrix &a, const FrameMatrix &b, int axis, double sign)
{
  return is_near(a.m[0][axis], sign * b.m[0][axis], kMostTurned) &&
         is_near(a.m[1][axis], sign * b.m[1][axis], kMostTurned) &&
         is_near(a.m[2][axis], sign * b.m[2][axis], kMostTurned);
}

/* An id with the table and the row that have it. */
struct IdPlace {
  std::string_view table;
  int row = 0;
};
/* `the id … is there twice, in row 3 of "x" and in row 0 of "y"; …` */
static void append_twice(string &out, PersistentId id, const IdPlace &first, const IdPlace &second)
{
  append(out, "the id ");
  append_hash(out, id);
  append(out, " is there twice, in row ");
  append_int(out, first.row);
  append(out, " of ");
  append_excerpt(out, first.table);
  append(out, " and in row ");
  append_int(out, second.row);
  append(out, " of ");
  append_excerpt(out, second.table);
  append(out, "; it can name only one instance");
}

/* The rows of a table, and where the first of them is in the list. */
struct TableRows {
  Placements rows;
  int first = 0;
};

/* A row of one of the tables. */
struct RowAt {
  const Placements &items;
  int row;
};

/* What is wrong with a part that is attached to @p parent. False if nothing is. */
static bool attached_fault(const RowAt &part, const RowAt &parent, AssemblyFault &fault)
{
  const Placements &items = part.items;
  const Connector *own = items.prototype(part.row).find(items.mate_connector->text(part.row));
  const Connector *there = parent.items.prototype(parent.row).find(items.attached_connector->text(part.row));
  if (!own || !there) {
    fault = AssemblyFault::ConnectorMissing;
    return true;
  }
  const Frame from_parent = joint_connector(parent.items.own_connector(parent.row, *there),
                                            items.mate_offset->number(part.row), joint_in(items, part.row));
  const Frame target = parent.items.frame_on(parent.row, from_parent);
  const Frame got = items.connector_frame(part.row, *own);
  const FrameMatrix a = matrix_of(target), b = matrix_of(got);
  fault = AssemblyFault::ConnectorsApart;
  return !same_origin(target, got) || !same_direction(a, b, 2, -1) || !same_direction(a, b, 0, 1);
}

/* The same for a part that was only placed on @p parent. A sign may face any way on its post, so only the z directions
 * have to agree. */
static bool placed_fault(const RowAt &part, const RowAt &parent, AssemblyFault &fault)
{
  const Connector *there = parent.items.prototype(parent.row).find(part.items.connector->text(part.row));
  if (!there) {
    fault = AssemblyFault::PlacedConnectorMissing;
    return true;
  }
  const Frame target = parent.items.connector_frame(parent.row, *there), got = part.items.frame(part.row);
  fault = AssemblyFault::PlacedApart;
  return !same_origin(target, got) || !same_direction(matrix_of(target), matrix_of(got), 2, 1);
}

static const char *fault_text(AssemblyFault fault)
{
  switch (fault) {
  case AssemblyFault::ParentMissing:
    return "attached to an instance that isn't in any of the tables";
  case AssemblyFault::ConnectorMissing:
    return "attached by a connector that the prototype of the part or of its parent doesn't have";
  case AssemblyFault::ConnectorsApart:
    return "attached, but the two connectors don't meet, as the part or its parent was moved or resized afterwards";
  case AssemblyFault::PlacedConnectorMissing:
    return "placed on a connector that the prototype of the instance there doesn't have";
  case AssemblyFault::PlacedApart:
    return "placed on a connector, but no longer there; if that is meant, take out the columns \"connector_of\" and "
           "\"connector\" with attr.remove";
  case AssemblyFault::JointLimit:
    return "attached by a joint that can't have its value";
  case AssemblyFault::Loop:
    return "attached to each other in a loop, so nothing says where they stand";
  }
  return "";
}

/* `, whose joint "left" has the value 120, but …` */
static void append_limit(string &out, const Placements &items, int row)
{
  Joint joint = joint_in(items, row);
  const JointFault fault = check_joint(joint);
  append(out, ", whose ");
  append_joint_fault(out, fault, joint, items.mate_name->text(row));
}

/* `; the loop is row 0 (id …) of "arms", row 2 (id …) of "poles"`, from the instance @p first on. */
static void append_loop(string &out, const AssemblyList &list, std::span<const AssemblyTable> tables, int first)
{
  constexpr int kMostNames = 8;
  if (list.instances[first].parent_at == first) {
    append(out, ", which is attached to itself");
    return;
  }
  append(out, "; the loop is ");
  int count = 0, at = first;
  do {
    if (count < kMostNames) {
      const AssemblyTable &table = tables[size_t(list.instances[at].table)];
      append(out, count == 0 ? "" : ", ");
      append_row(out, *table.items->ids(), list.instances[at].row);
      append(out, " of ");
      append_excerpt(out, table.name);
    }
    count++;
    at = list.instances[at].parent_at;
  } while (at != first);
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

/* `arms: attached, but …: 3 rows, the first is row 2 (id …)` */
static string report_text(const AssemblyReport &report, const AssemblyTable &table)
{
  string out;
  append(out, table.name);
  append(out, ": ");
  append(out, fault_text(report.fault));
  if (report.fault == AssemblyFault::ConnectorsApart && table.items->find(kMateColumn)) {
    append(out, ", or the value of the joint was changed");
  }
  append(out, ": ");
  if (report.rows.size() > 1) {
    append_int(out, int64_t(report.rows.size()));
    append(out, " rows, the first is ");
  }
  append_row(out, *table.items->ids(), report.rows[0]);
  return out;
}

/* By instance: whether it is on a loop of parents. Each instance is visited once: a walk ends at the first one that
 * some walk has seen, and if that was the same walk, the loop starts there. */
static Vector<uint8_t, 1> find_loops(const AssemblyList &list)
{
  const int count = int(list.instances.size());
  Vector<int, 1> walk; /* the walk that came first, or -1 */
  Vector<uint8_t, 1> out;
  walk.resize(size_t(count));
  out.resize(size_t(count));
  for (int i = 0; i < count; i++) {
    walk[i] = -1;
    out[i] = 0;
  }
  for (int i = 0; i < count; i++) {
    int at = i;
    while (at >= 0 && walk[at] < 0) {
      walk[at] = i;
      at = list.instances[at].parent_at;
    }
    while (at >= 0 && walk[at] == i && !out[at]) {
      out[at] = 1;
      at = list.instances[at].parent_at;
    }
  }
  return out;
}

bool read_assembly(std::span<const AssemblyTable> tables, AssemblyList &out, string &why)
{
  out = AssemblyList();
  why = "";
  Vector<TableRows, 1> all;
  int count = 0;
  for (const AssemblyTable &table : tables) {
    TableRows rows;
    rows.first = count;
    if (!read_placements(*table.items, table.name, PlacementRows::Instances, rows.rows, why)) {
      return false;
    }
    count += rows.rows.size();
    all.append(rows);
  }

  AssemblyList list;
  list.instances.reserve_exact(size_t(count));
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(count));
  for (int t = 0; t < int(all.size()); t++) {
    const Placements &items = all[t].rows;
    for (int row = 0; row < items.size(); row++) {
      AssemblyInstance made;
      made.id = items.id(row);
      made.prototype = &items.prototype(row);
      made.frame = items.frame(row);
      made.mirrored = items.is_mirrored(row);
      made.scale = items.scale(row);
      made.table = t;
      made.row = row;
      if (items.attached_to) {
        made.parent = (*items.attached_to->refs())[row];
      }
      if (!places.add(made.id, int(list.instances.size()))) {
        const AssemblyInstance &other = list.instances[places.lookup(made.id)];
        append_twice(why, made.id, {tables[size_t(other.table)].name, other.row}, {tables[size_t(t)].name, row});
        return false;
      }
      list.instances.append(made);
    }
  }

  for (AssemblyInstance &one : list.instances) {
    if (const int *at = one.parent == ident::kNoId ? nullptr : places.lookup_ptr(one.parent)) {
      one.parent_at = *at;
    }
  }
  const Vector<uint8_t, 1> in_loop = find_loops(list);

  for (int t = 0; t < int(all.size()); t++) {
    const Placements &items = all[t].rows;
    if (!items.attached_to && !items.connector_of) {
      continue;
    }
    AssemblyReport found[kAssemblyFaults];
    const auto add = [&](AssemblyFault fault, int row) { found[int(fault)].rows.append(row); };
    for (int row = 0; row < items.size(); row++) {
      const int own_at = all[t].first + row;
      AssemblyFault fault;
      if (items.attached_to) {
        const AssemblyInstance &one = list.instances[own_at];
        if (one.parent == ident::kNoId) {
          continue;
        }
        if (one.parent_at < 0) {
          add(AssemblyFault::ParentMissing, row);
        }
        else {
          const AssemblyInstance &there = list.instances[one.parent_at];
          if (attached_fault({items, row}, {all[there.table].rows, there.row}, fault)) {
            add(fault, row);
          }
        }
        if (Joint joint = joint_in(items, row); check_joint(joint) != JointFault::None) {
          add(AssemblyFault::JointLimit, row);
        }
        if (in_loop[own_at]) {
          add(AssemblyFault::Loop, row);
        }
        continue;
      }
      /* The instance under a placed part may not be meant to be shown, so it is no fault if it isn't there. */
      const PersistentId id = (*items.connector_of->refs())[row];
      const int *at = id == ident::kNoId ? nullptr : places.lookup_ptr(id);
      if (at) {
        const AssemblyInstance &there = list.instances[*at];
        if (placed_fault({items, row}, {all[there.table].rows, there.row}, fault)) {
          add(fault, row);
        }
      }
    }
    for (int i = 0; i < kAssemblyFaults; i++) {
      if (found[i].rows.size() > 0) {
        found[i].fault = AssemblyFault(i);
        found[i].table = t;
        found[i].text = report_text(found[i], tables[size_t(t)]);
        if (found[i].fault == AssemblyFault::JointLimit) {
          append_limit(found[i].text, items, found[i].rows[0]);
        }
        if (found[i].fault == AssemblyFault::Loop) {
          append_loop(found[i].text, list, tables, all[t].first + found[i].rows[0]);
        }
        list.reports.append(std::move(found[i]));
      }
    }
  }
  out = std::move(list);
  return true;
}

/* ---- The type `assembly` ---- */

AssemblyTables::AssemblyTables(Vector<Table, 1> tables) : tables_(std::move(tables)) {}

int64_t AssemblyTables::row_count() const
{
  int64_t sum = 0;
  for (int i = 0; i < size(); i++) {
    sum += items(i).size();
  }
  return sum;
}

Vector<AssemblyTable, 1> AssemblyTables::views() const
{
  Vector<AssemblyTable, 1> out;
  for (int i = 0; i < size(); i++) {
    out.append(AssemblyTable{view(name(i)), &items(i)});
  }
  return out;
}

int64_t AssemblyTables::bytes() const
{
  int64_t sum = kBlockBytes + int64_t(sizeof(AssemblyTables)) + heap_bytes(tables_);
  for (const Table &t : tables_) {
    sum += heap_bytes(t.name);
  }
  return sum;
}

static const AssemblyTables &as_tables(const Object &v)
{
  return static_cast<const AssemblyTables &>(v);
}

/* Whether no instance of @p items, which gets the name @p name, is in @p tables already. */
static bool has_new_ids(const Vector<AssemblyTables::Table, 1> &tables, const Collection &items, std::string_view name,
                        string &why)
{
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(items.size()));
  for (int row = 0; row < items.size(); row++) {
    places.insert((*items.ids())[row], row);
  }
  for (const AssemblyTables::Table &t : tables) {
    const IdArray &ids = *static_cast<const Collection &>(*t.items).ids();
    for (int row = 0; row < ids.size(); row++) {
      if (const int *at = places.lookup_ptr(ids[row])) {
        append_twice(why, ids[row], {view(t.name), row}, {name, *at});
        return false;
      }
    }
  }
  return true;
}

static ObjectPtr read_tables(const ReadContext &from, std::string_view bytes, string &why)
{
  litestl::io::ByteReader r(bytes.data(), bytes.size());
  const uint64_t count = r.u64();
  /* the lengths of a name and of a table */
  if (r.failed() || count > r.remaining() / 16) {
    why = "it has fewer bytes than its tables need";
    return ObjectPtr();
  }
  const TypeFns coll = coll_fns();
  Vector<AssemblyTables::Table, 1> tables;
  litestl::util::Set<PersistentId> seen;
  for (uint64_t i = 0; i < count; i++) {
    AssemblyTables::Table t;
    t.name = make_string(r.str());
    const std::string_view text = r.str();
    if (r.failed()) {
      why = "a table goes beyond the end";
      return ObjectPtr();
    }
    for (const AssemblyTables::Table &other : tables) {
      if (view(other.name) == view(t.name)) {
        why = "two tables have the name ";
        append_excerpt(why, view(t.name));
        return ObjectPtr();
      }
    }
    t.items = coll.read(from, text, why);
    Placements rows;
    if (t.name.size() == 0) {
      why = "a table has no name";
      return ObjectPtr();
    }
    if (!t.items || !read_placements(static_cast<const Collection &>(*t.items), view(t.name), PlacementRows::Instances,
                                     rows, why))
    {
      return ObjectPtr();
    }
    for (int row = 0; row < rows.size(); row++) {
      if (!seen.add(rows.id(row))) {
        why = "two instances have one id";
        return ObjectPtr();
      }
    }
    tables.append(std::move(t));
  }
  if (!r.at_end()) {
    why = "bytes are left over";
    return ObjectPtr();
  }
  return make_object(AssemblyTables(std::move(tables)));
}

static ObjectPtr rename_tables(const Object &v, const IdMap &map, string &why)
{
  Vector<AssemblyTables::Table, 1> out;
  for (const AssemblyTables::Table &t : as_tables(v).tables()) {
    ObjectPtr items = coll_fns().rename(*t.items, map, why);
    if (!items) {
      return ObjectPtr();
    }
    out.append(AssemblyTables::Table{t.name, std::move(items)});
  }
  return make_object(AssemblyTables(std::move(out)));
}

static void write_tables(const Object &v, string &out)
{
  litestl::io::ByteWriter w;
  w.u64(uint64_t(as_tables(v).size()));
  for (const AssemblyTables::Table &t : as_tables(v).tables()) {
    string items;
    coll_fns().write(*t.items, items);
    w.str(view(t.name));
    w.str(view(items));
  }
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

TypeFns assembly_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    h.u64(uint64_t(as_tables(v).size()));
    for (const AssemblyTables::Table &t : as_tables(v).tables()) {
      h.str(view(t.name));
      coll_fns().hash(*t.items, h);
    }
  };
  f.ids = [](const Object &v, IdList &out) {
    for (const AssemblyTables::Table &t : as_tables(v).tables()) {
      coll_fns().ids(*t.items, out);
    }
  };
  f.rename = rename_tables;
  f.write = write_tables;
  f.read = read_tables;
  f.bytes = [](const Object &v) { return as_tables(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    const TypeFns coll = coll_fns();
    for (const AssemblyTables::Table &t : as_tables(v).tables()) {
      out.append(Part{t.items.get(), coll.bytes});
      coll.parts(*t.items, out);
    }
  };
  return f;
}

/* ---- assembly.add ---- */

static void assembly_add(OpCall &call)
{
  constexpr int kBefore = 0, kName = 1, kItems = 2;
  const std::string_view name = view(call.input(kName).value().s);
  string message = op_says(call);
  if (name.empty()) {
    return call.fail(message + "the name is empty", kName);
  }
  Vector<AssemblyTables::Table, 1> tables;
  int64_t rows = 0;
  if (call.given(kBefore)) {
    const AssemblyTables &before = call.object<AssemblyTables>(kBefore);
    tables = before.tables();
    rows = before.row_count();
  }
  for (const AssemblyTables::Table &t : tables) {
    if (view(t.name) == name) {
      append(message, "the assembly has a table ");
      append_excerpt(message, name);
      return call.fail(message + " already", kName);
    }
  }
  const Placements items = read_placements(call, kItems, PlacementRows::Instances);
  if (!items || !check_row_count(call, rows + items.size())) {
    return;
  }
  string why;
  if (!has_new_ids(tables, *items.items, name, why)) {
    return call.fail(message + why, kItems);
  }
  tables.append(AssemblyTables::Table{make_string(name), call.input(kItems).shared_object()});
  call.give(0, make_object(AssemblyTables(std::move(tables))));
}

bool add_assembly_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType || table.find_type(kProtoType) == kNoType || table.find_type(kFrameType) == kNoType) {
    why = "assembly.add needs the types coll, frame and proto in the table first";
    return false;
  }
  TypeDef type;
  type.name = kAssemblyType;
  type.fns = assembly_fns();
  const TypeId assembly = table.add_type(std::move(type), why);
  if (assembly < 0) {
    return false;
  }
  OpDef add;
  add.name = "assembly.add";
  add.inputs.append(InputDef{"before", assembly, true, Value()});
  add.inputs.append(InputDef{"name", kString, false, Value()});
  add.inputs.append(InputDef{"items", coll, false, Value()});
  add.outputs.append(OutputDef{"parts", assembly});
  add.fn = assembly_add;
  add.tier = OpTier::Exact;
  return table.add_op(std::move(add), why) >= 0 && table.add_switch(assembly, why) >= 0;
}

/* ---- assembly.table ---- */

static void assembly_table(OpCall &call)
{
  constexpr int kParts = 0, kName = 1, kMostNames = 20;
  const AssemblyTables &parts = call.object<AssemblyTables>(kParts);
  const std::string_view name = view(call.input(kName).value().s);
  for (const AssemblyTables::Table &t : parts.tables()) {
    if (view(t.name) == name) {
      return call.give(0, t.items);
    }
  }
  string message = op_says(call);
  append(message, "the assembly has no table ");
  append_excerpt(message, name);
  append(message, "; it has ");
  for (int i = 0; i < std::min(parts.size(), kMostNames); i++) {
    append(message, i == 0 ? "" : ", ");
    append_excerpt(message, view(parts.name(i)));
  }
  if (parts.size() > kMostNames) {
    append(message, " and ");
    append_int(message, parts.size() - kMostNames);
    append(message, " more");
  }
  call.fail(std::move(message), kName);
}

bool add_assembly_table(OpTable &table, string &why)
{
  const TypeId assembly = table.find_type(kAssemblyType), coll = table.find_type(kCollType);
  if (assembly == kNoType || coll == kNoType) {
    why = "assembly.table needs the type assembly in the table first";
    return false;
  }
  OpDef op;
  op.name = "assembly.table";
  op.inputs.append(InputDef{"parts", assembly, false, Value()});
  op.inputs.append(InputDef{"name", kString, false, Value()});
  op.outputs.append(OutputDef{"items", coll});
  op.fn = assembly_table;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

/* ---- assembly.merge ---- */

/* Whether no instance is in both. */
static bool has_other_ids(const AssemblyTables &first, const AssemblyTables &second, string &why)
{
  struct Place {
    int table, row;
  };
  litestl::util::Map<PersistentId, Place> places;
  places.reserve(size_t(second.row_count()));
  for (int t = 0; t < second.size(); t++) {
    const IdArray &ids = *second.items(t).ids();
    for (int row = 0; row < ids.size(); row++) {
      places.insert(ids[row], Place{t, row});
    }
  }
  for (int t = 0; t < first.size(); t++) {
    const IdArray &ids = *first.items(t).ids();
    for (int row = 0; row < ids.size(); row++) {
      if (const Place *at = places.lookup_ptr(ids[row])) {
        append(why, "the id ");
        append_hash(why, ids[row]);
        append(why, " is in both, in row ");
        append_int(why, row);
        append(why, " of the table ");
        append_excerpt(why, view(first.name(t)));
        append(why, " of first and in row ");
        append_int(why, at->row);
        append(why, " of the table ");
        append_excerpt(why, view(second.name(at->table)));
        append(why, " of second; an assembly can have each part only once");
        return false;
      }
    }
  }
  return true;
}

static void assembly_merge(OpCall &call)
{
  constexpr int kFirst = 0, kSecond = 1, kPrefix = 2;
  const AssemblyTables &first = call.object<AssemblyTables>(kFirst), &second = call.object<AssemblyTables>(kSecond);
  const std::string_view prefix = view(call.input(kPrefix).value().s);
  string message = op_says(call);
  /* Tables without rows don't count for the limit of rows, so they have a limit of their own. */
  if (int64_t(first.size()) + second.size() > kMostMergedTables) {
    append(message, "first has ");
    append_int(message, first.size());
    append(message, " tables and second has ");
    append_int(message, second.size());
    append(message, ", but the result can have at most ");
    append_int(message, kMostMergedTables);
    return call.fail(std::move(message), kSecond);
  }
  if (!check_row_count(call, first.row_count() + second.row_count())) {
    return;
  }
  string why;
  if (!has_other_ids(first, second, why)) {
    return call.fail(message + why, kSecond);
  }

  Vector<AssemblyTables::Table, 1> tables = first.tables();
  Vector<std::string_view> taken;
  for (const AssemblyTables::Table &t : first.tables()) {
    taken.append(view(t.name));
  }
  std::sort(taken.begin(), taken.end());
  for (const AssemblyTables::Table &t : second.tables()) {
    if (int64_t(prefix.size()) + int64_t(t.name.size()) > kMostMergedName) {
      append(message, "with prefix, the name of the table ");
      append_excerpt(message, view(t.name));
      append(message, " of second has more than ");
      append_int(message, kMostMergedName);
      append(message, " bytes");
      return call.fail(std::move(message), kPrefix);
    }
    string name = make_string(prefix);
    append(name, view(t.name));
    if (std::binary_search(taken.begin(), taken.end(), view(name))) {
      if (prefix.empty()) {
        append(message, "first and second both have a table ");
        append_excerpt(message, view(name));
        append(message, "; set prefix, which is put before the names of second, for example to \"b \"");
      }
      else {
        append(message, "the table ");
        append_excerpt(message, view(t.name));
        append(message, " of second gets the name ");
        append_excerpt(message, view(name));
        append(message, ", but first has a table with this name; use another prefix");
      }
      return call.fail(std::move(message), kPrefix);
    }
    tables.append(AssemblyTables::Table{std::move(name), t.items});
  }
  call.give(0, make_object(AssemblyTables(std::move(tables))));
}

bool add_assembly_merge(OpTable &table, string &why)
{
  const TypeId assembly = table.find_type(kAssemblyType);
  if (assembly == kNoType) {
    why = "assembly.merge needs the type assembly in the table first";
    return false;
  }
  Value nothing;
  nothing.type = kString;
  OpDef op;
  op.name = "assembly.merge";
  op.inputs.append(InputDef{"first", assembly, false, Value()});
  op.inputs.append(InputDef{"second", assembly, false, Value()});
  op.inputs.append(InputDef{"prefix", kString, false, nothing});
  op.outputs.append(OutputDef{"parts", assembly});
  op.fn = assembly_merge;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
