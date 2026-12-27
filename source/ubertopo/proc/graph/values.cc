#include "ubertopo/proc/text/line_reader.h"
#include "ubertopo/proc/value/grid.h"

#include <algorithm>

namespace ubertopo::proc {

using detail::LineReader;

void value_slots(const Program &program, const OpTable &table, int def, Vector<ValueSlot> &out)
{
  const Definition &d = program.defs[def];
  for (size_t n = 0; n < d.nodes.size(); n++) {
    const Node &node = d.nodes[n];
    const OpDef *op = table.op(node.op);
    for (size_t p = 0; op && p < op->params.size(); p++) {
      if (!op->params[p].structural) {
        out.append(ValueSlot{ValueSlot::Kind::Param, int(n), int64_t(p), op->params[p].type});
      }
    }
    for (const Input &in : node.inputs) {
      if (in.source.kind == Source::Kind::Value) {
        const TypeId type = op ? op->inputs[int(in.key)].type
                               : find_socket(program.defs[node.group].ins, in.key)->type;
        out.append(ValueSlot{ValueSlot::Kind::Input, int(n), in.key, type});
      }
    }
  }
  for (size_t r = 0; r < d.results.size(); r++) {
    if (d.results[r].source.kind == Source::Kind::Value) {
      const TypeId type = find_socket(d.outs, d.results[r].key)->type;
      out.append(ValueSlot{ValueSlot::Kind::Result, int(r), d.results[r].key, type});
    }
  }
}

Hash128 snapshot_hash(const TypeDef &type, const Value &value)
{
  litestl::hash::Hasher128 h(ident::tag::ProcSnapshot);
  h.str(view(type.name)).i32(type.columns).u64(value.rows.size());
  for (const SnapshotRow &row : value.rows) {
    h.h128(row.id);
    for (int c = 0; c < type.columns; c++) {
      h.f64_bits(row.v[c]);
    }
  }
  return h.finish();
}

static int64_t slot_node(const Definition &def, const ValueSlot &slot)
{
  return slot.kind == ValueSlot::Kind::Result ? slot.key : def.nodes[slot.at].id;
}

/* `d1/41.height` */
static string slot_address(const Definition &def, const OpTable &table, int number, const ValueSlot &slot)
{
  string out = "d";
  append_int(out, number);
  out += '/';
  append_int(out, slot_node(def, slot));
  if (slot.kind == ValueSlot::Kind::Result) {
    return out;
  }
  out += '.';
  const OpDef *op = table.op(def.nodes[slot.at].op);
  if (!op) {
    append_int(out, slot.key);
  }
  else {
    append(out, view(slot.kind == ValueSlot::Kind::Param ? op->params[int(slot.key)].name
                                                         : op->inputs[int(slot.key)].name));
  }
  return out;
}

static bool is_snapshot(const OpTable &table, TypeId type)
{
  return table.type(type)->kind == TypeKind::Snapshot;
}

static bool is_list(const OpTable &table, TypeId type)
{
  return table.type(type)->kind == TypeKind::List;
}

static bool is_grid(const OpTable &table, TypeId type)
{
  return table.type(type)->kind == TypeKind::Grid;
}

static bool has_equal_ids(const Value &v)
{
  Vector<PersistentId> ids;
  for (const SnapshotRow &row : v.rows) {
    ids.append(row.id);
  }
  ids.sort([](const PersistentId &a, const PersistentId &b) { return a < b ? -1 : b < a ? 1 : 0; });
  for (size_t i = 1; i < ids.size(); i++) {
    if (ids[i] == ids[i - 1]) {
      return true;
    }
  }
  return false;
}

bool check_values(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
                  Error &error)
{
  auto fail = [&](ErrorCode code, int def, int64_t node, string message) {
    error = Error();
    error.code = code;
    error.def = def;
    error.def_label = program.defs[def].label;
    error.node = node;
    error.message = std::move(message);
    return false;
  };
  auto check_one = [&](int def, int64_t node, const string &name, const Value &v, TypeId type) {
    if (is_grid(table, type) && v.type == type) {
      const char *why = nullptr;
      const ValueFault fault = check_grid(v, why);
      const ErrorCode code = fault == ValueFault::TooLarge ? ErrorCode::TooLarge : ErrorCode::WrongType;
      return fault == ValueFault::Ok || fail(code, def, node, name + ": " + why);
    }
    switch (check_value(table, v, type)) {
    case ValueFault::Ok:
      break;
    case ValueFault::NotFinite:
      return fail(ErrorCode::NotFinite, def, node, name + " isn't finite");
    case ValueFault::WrongType:
      return fail(ErrorCode::WrongType, def, node, name + " isn't a " + table.type(type)->name);
    case ValueFault::TooLarge:
      return fail(ErrorCode::TooLarge, def, node, name + ": " + list_fault_text(ValueFault::TooLarge));
    }
    if (is_list(table, type) && v.object) {
      Vector<PersistentId> names;
      string why;
      if (!name_entries(*as_list(v.object.get()), names, why)) {
        return fail(ErrorCode::DuplicateId, def, node, name + ": " + why);
      }
    }
    if (is_snapshot(table, type) && has_equal_ids(v)) {
      return fail(ErrorCode::DuplicateId, def, node, name + " has two rows with one id");
    }
    return true;
  };
  if (values.defs.size() != program.defs.size()) {
    return fail(ErrorCode::MissingInput, program.root, 0, "the values are for another number of definitions");
  }
  Vector<ValueSlot> slots;
  for (int d : layout.order) {
    slots.clear();
    value_slots(program, table, d, slots);
    if (values.defs[d].size() != slots.size()) {
      return fail(ErrorCode::MissingInput, d, 0, "the definition has another number of values");
    }
    for (size_t i = 0; i < slots.size(); i++) {
      const string name = slot_address(program.defs[d], table, layout.number[d], slots[i]);
      if (!check_one(d, slot_node(program.defs[d], slots[i]), name, values.defs[d][i], slots[i].type)) {
        return false;
      }
    }
  }
  const Definition &root = program.defs[program.root];
  if (values.inputs.size() != root.ins.size()) {
    return fail(ErrorCode::MissingInput, program.root, 0, "the root has another number of inputs");
  }
  for (size_t i = 0; i < root.ins.size(); i++) {
    string name = "input ";
    append_int(name, root.ins[i].id);
    if (values.inputs[i].is_none()) {
      if (!layout.root_accepts_none[i]) {
        return fail(ErrorCode::NoneNotAllowed, program.root, 0, name + " needs a value");
      }
      continue;
    }
    if (is_list(table, root.ins[i].type)) {
      return fail(ErrorCode::NoLiteral, program.root, 0, name + " takes a list, so it can only be `none`");
    }
    if (!check_one(program.root, 0, name, values.inputs[i], root.ins[i].type)) {
      return false;
    }
  }
  return true;
}

/* `list d1/30.corners corner 2 at key` and its rows */
static void append_list(string &out, const OpTable &table, const TypeDef &type, std::string_view address,
                        const List *list)
{
  const int size = list ? list->size() : 0;
  append(out, "list ");
  append(out, address);
  out += ' ';
  append(out, view(type.name));
  out += ' ';
  append_int(out, size);
  for (const ListType::Field &f : type.list->fields) {
    out += ' ';
    append(out, view(f.name));
  }
  out += '\n';
  for (int e = 0; e < size; e++) {
    append(out, "  row");
    for (int i = 0; i < int(type.list->fields.size()); i++) {
      out += ' ';
      append_literal(out, table, list->value(e, i));
    }
    out += '\n';
  }
}

/* `grid d3/10.heights samples HASH 5 9`, and its rows if it is small enough */
static void append_grid(string &out, const TypeDef &type, std::string_view address, const Value &v)
{
  append(out, "grid ");
  append(out, address);
  out += ' ';
  append(out, view(type.name));
  out += ' ';
  append_hash(out, grid_hash(v));
  out += ' ';
  append_int(out, v.grid.rows);
  out += ' ';
  append_int(out, v.grid.columns);
  out += '\n';
  const Grid *grid = as_grid(v.object.get());
  for (int r = 0; grid && grid_in_text(v.grid) && r < grid->rows(); r++) {
    append(out, "  row");
    for (int c = 0; c < grid->columns(); c++) {
      out += ' ';
      append_float(out, grid->at(r, c));
    }
    out += '\n';
  }
}

string write_values(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
                    Hash128 graph)
{
  string out = "ubertopo-run 1\ngraph ";
  append_hash(out, graph);
  out += '\n';
  string snapshots; /* and grids */
  Vector<ValueSlot> slots;
  for (int d : layout.order) {
    slots.clear();
    value_slots(program, table, d, slots);
    for (size_t i = 0; i < slots.size(); i++) {
      const Value &v = values.defs[d][i];
      const string address = slot_address(program.defs[d], table, layout.number[d], slots[i]);
      if (is_list(table, slots[i].type)) {
        append_list(out, table, *table.type(slots[i].type), view(address), as_list(v.object.get()));
        continue;
      }
      if (is_grid(table, slots[i].type)) {
        append_grid(snapshots, *table.type(slots[i].type), view(address), v);
        continue;
      }
      if (!is_snapshot(table, slots[i].type)) {
        append(out, "value ");
        append(out, view(address));
        out += ' ';
        append_literal(out, table, v);
        out += '\n';
        continue;
      }
      const TypeDef &type = *table.type(slots[i].type);
      append(snapshots, view(type.name));
      snapshots += ' ';
      append(snapshots, view(address));
      snapshots += ' ';
      append_hash(snapshots, snapshot_hash(type, v));
      snapshots += '\n';
      for (const SnapshotRow &row : v.rows) {
        append(snapshots, "  ");
        append(snapshots, view(type.row));
        snapshots += ' ';
        append_hash(snapshots, row.id);
        for (int c = 0; c < type.columns; c++) {
          snapshots += ' ';
          append_float(snapshots, row.v[c]);
        }
        snapshots += '\n';
      }
    }
  }
  const Definition &root = program.defs[program.root];
  for (size_t i = 0; i < root.ins.size(); i++) {
    append(out, "input ");
    append_int(out, root.ins[i].id);
    out += ' ';
    if (values.inputs[i].is_none()) {
      append(out, "none");
    }
    else {
      append_literal(out, table, values.inputs[i]);
    }
    out += '\n';
  }
  append(out, view(snapshots));
  append(out, "end\n");
  return out;
}

/* The number at token @p at. */
static bool read_number(LineReader &r, size_t at, double &out)
{
  switch (parse_float(r.tokens[at], out)) {
  case NumberResult::Ok:
    break;
  case NumberResult::NotFinite:
    return r.fail(ErrorCode::NotFinite, "NaN, infinity and numbers out of a double's range aren't allowed");
  case NumberResult::Malformed:
    return r.malformed("a number");
  }
  return true;
}

/* Reads the snapshot whose first line is the current one, and goes to the line after it. */
static bool read_snapshot(LineReader &r, const TypeDef &type, TypeId id, Value &out)
{
  Hash128 hash;
  if (!parse_hash(r.tokens[2], hash)) {
    return r.malformed("the snapshot's hash");
  }
  out = Value();
  out.type = id;
  const int line = r.line;
  while (r.next()) {
    if (r.indent != 2) {
      if (snapshot_hash(type, out) != hash) {
        r.line = line;
        return r.fail(ErrorCode::WrongType, "the snapshot's rows don't have the hash in its first line");
      }
      return true;
    }
    SnapshotRow row;
    if (!r.is(2, view(type.row), size_t(type.columns) + 2) || !parse_hash(r.tokens[1], row.id)) {
      return r.malformed("a row of the snapshot: its name, an id and its numbers");
    }
    for (int c = 0; c < type.columns; c++) {
      if (!read_number(r, size_t(c) + 2, row.v[c])) {
        return false;
      }
    }
    out.rows.append(row);
  }
  return false;
}

/* The same for a grid. One that has no rows in the text keeps only its name: whether its size is the
 * right one shows when an op gets the samples. */
static bool read_grid(LineReader &r, const TypeDef &type, TypeId id, Value &out)
{
  GridName name;
  if (r.tokens.size() != 6 || r.tokens[2] != view(type.name) || !parse_hash(r.tokens[3], name.hash) ||
      !parse_int(r.tokens[4], name.rows) || !parse_int(r.tokens[5], name.columns)) {
    string message = "the grid's type, its hash and its numbers of rows and columns: `";
    append(message, view(type.name));
    append(message, " HASH ROWS COLUMNS`");
    return r.malformed(view(message));
  }
  const ValueFault fault = check_grid_size(name.rows, name.columns);
  if (fault != ValueFault::Ok) {
    return r.fail(fault == ValueFault::TooLarge ? ErrorCode::TooLarge : ErrorCode::Malformed, grid_size_text(fault));
  }
  if (!grid_in_text(name)) {
    out = grid_value(id, name);
    return r.next() && (r.indent == 0 || r.malformed("no rows, as a grid of more than 4096 samples isn't in the text"));
  }
  Vector<double, 1> samples;
  const int line = r.line;
  int64_t rows = 0;
  while (r.next()) {
    if (r.indent != 2 || rows == name.rows) {
      if (r.indent == 2 || rows != name.rows) {
        r.line = line;
        return r.malformed("as many rows as the grid's first line says");
      }
      string why;
      const GridPtr grid = Grid::make(name.rows, name.columns, std::move(samples), why);
      if (!grid || grid->hash() != name.hash) {
        r.line = line;
        return r.fail(ErrorCode::WrongType, "the grid's rows don't have the hash in its first line");
      }
      out = grid_value(id, grid);
      return true;
    }
    if (!r.is(2, "row", size_t(name.columns) + 1)) {
      return r.malformed("a row of the grid: `row` and a number for each column");
    }
    for (int64_t c = 0; c < name.columns; c++) {
      double v = 0;
      if (!read_number(r, size_t(c) + 1, v)) {
        return false;
      }
      samples.append(v);
    }
    rows++;
  }
  return false;
}

/* The same for the list whose first line is the current one. The count in that line is only compared:
 * it may be a lie, so nothing is allocated for it. */
static bool read_list(LineReader &r, const OpTable &table, TypeId id, Value &out)
{
  const TypeDef &type = *table.type(id);
  const Vector<ListType::Field> &fields = type.list->fields;
  auto expected = [&]() {
    string message = "the list's type, its number of entries and the names of its fields: `";
    append(message, view(type.name));
    append(message, " COUNT");
    for (const ListType::Field &f : fields) {
      message += ' ';
      append(message, view(f.name));
    }
    message += '`';
    return r.malformed(view(message));
  };
  int64_t count = 0;
  bool ok = r.tokens.size() == fields.size() + 4 && r.tokens[2] == view(type.name) &&
            parse_int(r.tokens[3], count) && count >= 0;
  for (size_t i = 0; ok && i < fields.size(); i++) {
    ok = r.tokens[i + 4] == view(fields[i].name);
  }
  if (!ok) {
    return expected();
  }
  if (count > kMaxListEntries) {
    return r.fail(ErrorCode::TooLarge, list_fault_text(ValueFault::TooLarge));
  }
  size_t width = 1;
  for (const ListType::Field &f : fields) {
    width += size_t(std::max(components(f.kind), 1));
  }

  ListBuilder builder(type.list);
  Vector<Value> values;
  values.resize(fields.size());
  const int line = r.line;
  while (r.next()) {
    if (r.indent != 2 || builder.size() == count) {
      if (r.indent == 2 || builder.size() != count) {
        r.line = line;
        return r.malformed("as many rows as the list's first line says");
      }
      out = list_value(id, builder.finish());
      return true;
    }
    if (!r.is(2, "row", width)) {
      return r.malformed("a row of the list: `row` and a value for each field");
    }
    size_t at = 1;
    for (size_t i = 0; i < fields.size(); i++) {
      const size_t tokens = size_t(std::max(components(fields[i].kind), 1));
      if (!read_literal(r, table, fields[i].type, at, tokens, values[i])) {
        return false;
      }
      at += tokens;
    }
    builder.append(values.data());
  }
  return false;
}

/* The lines have to be exactly those that the graph asks for, so the reader goes through the graph
 * and compares. `next` is called once a line is used up. */
static bool read_lines(LineReader &r, const Program &program, const OpTable &table, const Layout &layout,
                       Hash128 graph, RunValues &values)
{
  if (!r.next()) {
    return false;
  }
  if (!r.is(0, "ubertopo-run", 2) || r.tokens[1] != "1") {
    return r.malformed("`ubertopo-run 1`");
  }
  Hash128 named;
  if (!r.next()) {
    return false;
  }
  if (!r.is(0, "graph", 2) || !parse_hash(r.tokens[1], named)) {
    return r.malformed("`graph` and the hash of the graph's text");
  }
  if (named != graph) {
    return r.fail(ErrorCode::WrongGraph, "the values are for a graph with another hash");
  }
  if (!r.next()) {
    return false;
  }

  auto expect = [&](std::string_view word, std::string_view address) {
    if (r.indent == 0 && r.tokens.size() >= 3 && r.tokens[0] == word && r.tokens[1] == address) {
      return true;
    }
    string message = "expected `";
    append(message, word);
    message += ' ';
    append(message, address);
    append(message, "` and its value");
    return r.fail(ErrorCode::MissingInput, std::move(message));
  };
  auto enter = [&](int def, int64_t node) {
    r.def = def;
    r.def_label = program.defs[def].label;
    r.node = node;
  };

  Vector<ValueSlot> slots;
  values.defs.resize(program.defs.size());
  for (const bool snapshots : {false, true}) {
    for (int d : layout.order) {
      const Definition &def = program.defs[d];
      slots.clear();
      value_slots(program, table, d, slots);
      values.defs[d].resize(slots.size());
      for (size_t i = 0; i < slots.size(); i++) {
        const TypeDef &type = *table.type(slots[i].type);
        const bool grid = type.kind == TypeKind::Grid;
        if ((grid || is_snapshot(table, slots[i].type)) != snapshots) {
          continue;
        }
        enter(d, slot_node(def, slots[i]));
        const string address = slot_address(def, table, layout.number[d], slots[i]);
        Value &v = values.defs[d][i];
        const bool list = type.kind == TypeKind::List;
        const std::string_view word = grid ? "grid" : snapshots ? view(type.name) : list ? "list" : "value";
        if (!expect(word, view(address))) {
          return false;
        }
        if (grid) {
          if (!read_grid(r, type, slots[i].type, v)) {
            return false;
          }
          continue;
        }
        if (list) {
          if (!read_list(r, table, slots[i].type, v)) {
            return false;
          }
          continue;
        }
        if (snapshots ? !read_snapshot(r, type, slots[i].type, v)
                      : !read_literal(r, table, slots[i].type, 2, v) || !r.next()) {
          return false;
        }
      }
    }
    if (snapshots) {
      break;
    }
    const Definition &root = program.defs[program.root];
    for (size_t i = 0; i < root.ins.size(); i++) {
      enter(program.root, 0);
      string id;
      append_int(id, root.ins[i].id);
      if (!expect("input", view(id))) {
        return false;
      }
      Value v;
      const bool none = r.tokens.size() == 3 && r.tokens[2] == "none";
      if (none && !layout.root_accepts_none[i]) {
        return r.fail(ErrorCode::NoneNotAllowed, string("input ") + id + " needs a value");
      }
      if (!none && !read_literal(r, table, root.ins[i].type, 2, v)) {
        return false;
      }
      values.inputs.append(std::move(v));
      if (!r.next()) {
        return false;
      }
    }
  }
  r.def = -1;
  r.node = 0;
  return r.finish();
}

bool read_values(std::string_view text, const Program &program, const OpTable &table, const Layout &layout,
                 Hash128 graph, const Limits &limits, RunValues &values, Error &error)
{
  values = RunValues();
  error = Error();
  LineReader r(text, error);
  return r.check_size(limits) && read_lines(r, program, table, layout, graph, values) &&
         check_values(program, table, layout, values, error) &&
         detail::check_canonical(r, text, view(write_values(program, table, layout, values, graph)));
}

} // namespace ubertopo::proc
