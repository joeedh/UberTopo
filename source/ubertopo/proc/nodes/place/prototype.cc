/* Prototypes (docs/plans/2026-12-24-placement-record/prototypes.md): the value, its saved form, and the ops
 * proto.make.TYPE, proto.entry and column.lookup. All are exact: they copy, hash and compare, and make frames from
 * directions. */

#include "ubertopo/proc/nodes/place/prototype.h"

#include "ubertopo/proc/graph/ir.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/run/ids.h"
#include "ubertopo/proc/value/bytes.h"

#include "litestl/io/bytes.h"

namespace ubertopo::proc {

using litestl::io::ByteReader;
using litestl::io::ByteWriter;

/* ---- The value ---- */

Prototype::Prototype(const OpTable &table, Datum content, Vector<Connector, 1> connectors)
    : content_(std::move(content)), type_name_(table.type(content_.type())->name),
      fns_(table.type(content_.type())->fns), connectors_(std::move(connectors))
{
  if (!content_.has_ids() && content_.book().depth != 0) {
    /* the depth isn't in the hash of a value without ids, so two saved forms would have one hash */
    content_ = Datum(table, content_.type(), content_.shared_object(), IdBook(), false);
  }
  connectors_.contract();
  connectors_.sort([](const Connector &a, const Connector &b) { return view(a.name).compare(view(b.name)); });
  Hasher128 h(ident::tag::ProcColumn);
  h.str("prototype").str(view(type_name_)).h128(content_.hash()).u64(connectors_.size());
  for (const Connector &c : connectors_) {
    h.str(view(c.name)).str(view(c.kind));
    for (const double v : c.frame.at) {
      h.f64_bits(v);
    }
    for (const double v : c.frame.turn) {
      h.f64_bits(v);
    }
  }
  hash_ = h.finish();
}

const Connector *Prototype::find(std::string_view name) const
{
  int from = 0, to = int(connectors_.size());
  while (from < to) {
    const int middle = (from + to) / 2;
    if (view(connectors_[middle].name) < name) {
      from = middle + 1;
    }
    else {
      to = middle;
    }
  }
  return from < int(connectors_.size()) && view(connectors_[from].name) == name ? &connectors_[from] : nullptr;
}

int64_t Prototype::bytes() const
{
  int64_t sum = kBlockBytes + int64_t(sizeof(Prototype)) + (has_book() ? 0 : content_.own_bytes()) +
                heap_bytes(type_name_) + exact_bytes(connectors_);
  for (const Connector &c : connectors_) {
    sum += heap_bytes(c.name) + heap_bytes(c.kind);
  }
  return sum;
}

/* ---- What can be a content ---- */

static string make_op_name(std::string_view type)
{
  return string("proto.make.") + make_string(type);
}

/* Why a value of the type can't be in a prototype; null if it can. Reading a file relies on it: a type that can hold
 * prototypes would allow a nesting without an end. */
static const char *refusal(const TypeDef &type)
{
  if (type.kind != TypeKind::Opaque) {
    return "isn't opaque";
  }
  for (const char *name : {kCollType, kColumnType, kProtoType, kAssemblyType}) {
    if (view(type.name) == name) {
      return "can hold prototypes itself";
    }
  }
  return type.fns.empty() ? "has no functions" : nullptr;
}

/* ---- The saved form ---- */

static void write_prototype(const Prototype &p, string &out)
{
  ByteWriter w;
  string content;
  p.content_fns().write(*p.content().object(), content);
  w.str(view(p.type_name()));
  w.str(view(content));
  const IdBook &book = p.content().book();
  w.i64(book.depth);
  w.u64(book.others.size());
  for (const IdBook::Level &l : book.others) {
    w.put(&l.id, sizeof(l.id));
    w.i64(l.level);
  }
  w.u64(book.pairs.size());
  for (const IdBook::Pair &pair : book.pairs) {
    w.put(&pair.id, sizeof(pair.id));
    w.i64(pair.node);
    w.put(&pair.inner, sizeof(pair.inner));
  }
  w.u64(p.connectors().size());
  for (const Connector &c : p.connectors()) {
    w.str(view(c.name));
    w.str(view(c.kind));
    w.put(c.frame.at, sizeof(c.frame.at));
    w.put(c.frame.turn, sizeof(c.frame.turn));
  }
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

/* A number of things that take at least @p each bytes, so that no more is allocated than the bytes could be worth. */
static bool read_count(ByteReader &r, size_t each, uint64_t &count)
{
  count = r.u64();
  return !r.failed() && count <= r.remaining() / each;
}

/* As read_state() reads a book from its lines. Whether it fits the ids is for check_book() to say. */
static bool read_book(ByteReader &r, int max_depth, IdBook &out, string &why)
{
  const int64_t depth = r.i64();
  if (r.failed() || depth < 0 || depth > max_depth) {
    why = "the depth of the content isn't from 0 to the greatest one";
    return false;
  }
  out.depth = int(depth);
  uint64_t count = 0;
  if (!read_count(r, 24, count)) {
    why = "it has fewer bytes than its levels need";
    return false;
  }
  out.others.reserve_exact(size_t(count));
  for (uint64_t i = 0; i < count; i++) {
    IdBook::Level l;
    r.get(&l.id, sizeof(l.id));
    const int64_t level = r.i64();
    if (level < -1 || level >= depth || (i > 0 && !(out.others.last().id < l.id))) {
      why = "the levels aren't below the depth, or their ids aren't in order";
      return false;
    }
    l.level = int(level);
    out.others.append(l);
  }
  if (!read_count(r, 40, count)) {
    why = "it has fewer bytes than its pairs need";
    return false;
  }
  out.pairs.reserve_exact(size_t(count));
  for (uint64_t i = 0; i < count; i++) {
    IdBook::Pair p;
    r.get(&p.id, sizeof(p.id));
    p.node = r.i64();
    r.get(&p.inner, sizeof(p.inner));
    if (p.node < 1 || p.node > kMaxId || (i > 0 && !(out.pairs.last().id < p.id))) {
      why = "a pair has no group node, or the ids of the pairs aren't in order";
      return false;
    }
    out.pairs.append(p);
  }
  return true;
}

static bool read_connectors(ByteReader &r, Vector<Connector, 1> &out, string &why)
{
  /* two lengths and a frame */
  uint64_t count = 0;
  if (!read_count(r, 8 + 8 + sizeof(Frame::at) + sizeof(Frame::turn), count) || count > uint64_t(kMaxListEntries)) {
    why = "it has fewer bytes than its connectors need, or too many connectors";
    return false;
  }
  for (uint64_t i = 0; i < count; i++) {
    Connector c;
    c.name = make_string(r.str());
    c.kind = make_string(r.str());
    r.get(c.frame.at, sizeof(c.frame.at));
    r.get(c.frame.turn, sizeof(c.frame.turn));
    if (r.failed()) {
      why = "a connector goes beyond the end";
      return false;
    }
    if (c.name.size() == 0 || (i > 0 && !(view(out.last().name) < view(c.name)))) {
      why = "a connector has no name, or the connectors aren't sorted by name";
      return false;
    }
    if (!has_one_form(c.frame)) {
      why = "the frame of a connector isn't in its one form";
      return false;
    }
    out.append(std::move(c));
  }
  return true;
}

static ObjectPtr read_prototype(const ReadContext &from, std::string_view bytes, string &why)
{
  ByteReader r(bytes.data(), bytes.size());
  const std::string_view name = r.str(), content = r.str();
  if (r.failed()) {
    why = "the content of a prototype goes beyond the end";
    return ObjectPtr();
  }
  const TypeId type = from.table.find_type(name);
  const char *wrong = type == kNoType ? "isn't there" : refusal(*from.table.type(type));
  if (!wrong && from.table.find_op(view(make_op_name(name))) < 0) {
    wrong = "has no op proto.make";
  }
  if (wrong) {
    why = "the content of a prototype has the type ";
    append_excerpt(why, name);
    append(why, ", which ");
    append(why, wrong);
    return ObjectPtr();
  }
  ObjectPtr object = from.table.type(type)->fns.read(from, content, why);
  if (!object) {
    why = string("the content of a prototype: ") + why;
    return ObjectPtr();
  }
  IdBook book;
  bool has_ids = false;
  if (!read_book(r, from.max_depth, book, why) || !check_book(from.table, type, *object, book, has_ids, why)) {
    return ObjectPtr();
  }
  if (!has_ids && book.depth != 0) {
    why = "a content without ids has a depth";
    return ObjectPtr();
  }
  Vector<Connector, 1> connectors;
  if (!read_connectors(r, connectors, why)) {
    return ObjectPtr();
  }
  if (!r.at_end()) {
    why = "bytes are left over after a prototype";
    return ObjectPtr();
  }
  Datum value(from.table, type, std::move(object), std::move(book), has_ids);
  return make_object(Prototype(from.table, std::move(value), std::move(connectors)));
}

TypeFns proto_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { h.h128(as_prototype(v).hash()); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return ObjectPtr(&v); };
  f.write = [](const Object &v, string &out) { write_prototype(as_prototype(v), out); };
  f.read = read_prototype;
  f.bytes = [](const Object &v) { return as_prototype(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    const Prototype &p = as_prototype(v);
    const Object &content = *p.content().object();
    out.append(Part{&content, p.content_fns().bytes});
    if (p.has_book()) {
      out.append(p.content().own_part());
    }
    if (p.content_fns().parts) {
      p.content_fns().parts(content, out);
    }
  };
  return f;
}

/* ---- The ops ---- */

/* proto.make.TYPE */
static void proto_make(OpCall &call)
{
  constexpr int kContent = 0, kBefore = 1;
  constexpr int kName = 0, kKind = 1, kAt = 2, kX = 3, kZ = 4;
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List *before = call.given(kBefore) ? as_list(call.input(kBefore).object()) : nullptr;
  Vector<Connector, 1> connectors;
  for (int i = 0; i < records.size(); i++) {
    const List &list = *records.list;
    const int blamed = before && i < before->size() ? kBefore : -1;
    string message = op_says(call);
    append(message, "connector ");
    if (!list.has_key(i)) {
      append_int(message, i);
      append(message, " has no name");
      return call.fail(std::move(message), blamed);
    }
    double at[3], x[3], z[3];
    for (int c = 0; c < 3; c++) {
      at[c] = list.number(i, kAt, c);
      x[c] = list.number(i, kX, c);
      z[c] = list.number(i, kZ, c);
    }
    Connector made;
    made.name = list.text(i, kName);
    made.kind = list.text(i, kKind);
    const DirectionFault fault = frame_from_directions(at, x, z, made.frame);
    if (fault != DirectionFault::None) {
      append_excerpt(message, view(made.name));
      append(message, ": ");
      append(message, direction_fault_text(fault));
      return call.fail(std::move(message), blamed);
    }
    connectors.append(std::move(made));
  }
  call.give(0, make_object(Prototype(call.table(), call.input(kContent), std::move(connectors))));
}

static constexpr const char *kEntryName = "name", *kEntryPrototype = "prototype";

static void proto_entry(OpCall &call)
{
  constexpr int kBefore = 0, kName = 1, kPrototype = 2;
  const std::string_view name = view(call.input(kName).value().s);
  string message = op_says(call);
  if (name.empty()) {
    return call.fail(message + "the name is empty", kName);
  }
  const Collection *before = call.given(kBefore) ? &call.object<Collection>(kBefore) : nullptr;
  const Cells *names = before ? before->find(kEntryName) : nullptr;
  const Cells *prototypes = before ? before->find(kEntryPrototype) : nullptr;
  if (before && (before->columns().size() != 2 || !names || names->type() != CellType::String || !prototypes ||
                 prototypes->type() != CellType::Prototype))
  {
    append(message, "before has to have a column \"name\" of string, a column \"prototype\" of prototype, ");
    append(message, "and no others");
    append_columns(message, *before);
    return call.fail(std::move(message), kBefore);
  }
  const int count = before ? before->size() : 0;
  for (int row = 0; row < count; row++) {
    if (names->text(row) == name) {
      string what("has the name ");
      append_excerpt(what, name);
      append(what, " already");
      return fail_row(call, *before->ids(), row, view(what), kBefore);
    }
  }
  if (!check_row_count(call, int64_t(count) + 1)) {
    return;
  }
  Rows rows(count + 1);
  CellsBuilder all_names(CellType::String, count + 1), all_prototypes(CellType::Prototype, count + 1);
  if (before) {
    Vector<int, 1> kept;
    kept.reserve_exact(size_t(count));
    for (int row = 0; row < count; row++) {
      rows.add((*before->ids())[row], (*before->draw_keys())[row]);
      kept.append(row);
    }
    all_names.add_rows(*names, kept);
    all_prototypes.add_rows(*prototypes, kept);
  }
  rows.add(call.make_id(name), ident::derive(ident::tag::ProcDraw, "name", name));
  all_names.add_text(name);
  all_prototypes.add_prototype(call.input(kPrototype).shared_object());
  string why;
  CellsPtr finished = all_names.finish(why);
  if (!finished) {
    return call.fail(message + why, kName);
  }
  Collection out(std::move(rows));
  out.set(kEntryName, std::move(finished));
  out.set(kEntryPrototype, all_prototypes.finish(why));
  call.give(0, make_object(std::move(out)));
}

/* As name_entries() names an entry. */
static Hash128 name_key(std::string_view text)
{
  return ident::derive(ident::tag::ProcEntry, "key", text);
}

static void column_lookup(OpCall &call)
{
  constexpr int kKeys = 0, kFrom = 1;
  if (!needs_type(call, kKeys, CellType::String)) {
    return;
  }
  const ColumnValues &keys = call.object<ColumnValues>(kKeys);
  const Collection &from = call.object<Collection>(kFrom);
  const std::string_view key = view(call.param(0).s), value = view(call.param(1).s);
  const Cells *names = typed_column(call, kFrom, key, CellType::String);
  if (!names) {
    return;
  }
  const Cells *values = from.find(value);
  if (!values) {
    return fail_no_column(call, kFrom, value);
  }
  litestl::util::Map<Hash128, int> places;
  places.reserve(size_t(from.size()));
  for (int row = 0; row < from.size(); row++) {
    const Hash128 hash = name_key(names->text(row));
    if (const int *first = places.lookup_ptr(hash)) {
      string what("of from has the same ");
      append_excerpt(what, key);
      append(what, " as row ");
      append_int(what, *first);
      append(what, ": ");
      append_excerpt(what, names->text(row));
      return fail_row(call, *from.ids(), row, view(what), kFrom);
    }
    places.insert(hash, row);
  }
  RowMap map;
  map.at.reserve_exact(size_t(keys.cells().size()));
  for (int row = 0; row < keys.cells().size(); row++) {
    const std::string_view text = keys.cells().text(row);
    const int *place = places.lookup_ptr(name_key(text));
    if (!place) {
      string what("of keys has ");
      append_excerpt(what, text);
      append(what, ", which from doesn't have in ");
      append_excerpt(what, key);
      return fail_row(call, *keys.rows(), row, view(what), kKeys);
    }
    map.at.append(*place);
  }
  string why;
  CellsPtr found = take_rows(CellsPtr(values), map, why);
  if (!found) {
    return call.fail(op_says(call) + why, kFrom);
  }
  give_column(call, 0, keys.rows(), std::move(found));
}

/* ---- The table ---- */

static bool add_connectors(OpTable &table, string &why)
{
  Value forward, up;
  forward.type = up.type = kVec3;
  forward.f[0] = up.f[2] = 1;
  ListDef def;
  def.name = kConnectorType;
  def.key = "name";
  def.fields.append(FieldDef{"name", kString, Value()});
  def.fields.append(FieldDef{"kind", kString, Value()});
  def.fields.append(FieldDef{"at", kVec3, Value()});
  def.fields.append(FieldDef{"x", kVec3, forward});
  def.fields.append(FieldDef{"z", kVec3, up});
  return table.add_list(std::move(def), why) >= 0;
}

bool add_prototype_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  if (coll == kNoType || column == kNoType) {
    why = "prototypes need the types coll and column in the table first";
    return false;
  }
  TypeDef type;
  type.name = kProtoType;
  type.fns = proto_fns();
  const TypeId proto = table.add_type(std::move(type), why);
  if (proto < 0 || !add_connectors(table, why)) {
    return false;
  }
  OpDef entry;
  entry.name = "proto.entry";
  entry.inputs.append(InputDef{"before", coll, true, Value()});
  entry.inputs.append(InputDef{"name", kString, false, Value()});
  entry.inputs.append(InputDef{"prototype", proto, false, Value()});
  entry.outputs.append(OutputDef{"items", coll});
  entry.fn = proto_entry;
  entry.tier = OpTier::Exact;
  OpDef lookup;
  lookup.name = "column.lookup";
  lookup.inputs.append(InputDef{"keys", column, false, Value()});
  lookup.inputs.append(InputDef{"from", coll, false, Value()});
  lookup.outputs.append(OutputDef{"values", column});
  lookup.params.append(ParamDef{"key", kString, true, Value()});
  lookup.params.append(ParamDef{"value", kString, true, Value()});
  lookup.fn = column_lookup;
  lookup.tier = OpTier::Exact;
  return table.add_op(std::move(entry), why) >= 0 && table.add_op(std::move(lookup), why) >= 0 &&
         table.add_switch(proto, why) >= 0;
}

int add_prototypes(OpTable &table, TypeId type, string &why)
{
  const TypeDef *content = table.type(type);
  const TypeId proto = table.find_type(kProtoType), connector = table.find_type(kConnectorType);
  if (!content || proto == kNoType || connector == kNoType) {
    why = content ? "proto.make needs the types proto and connector in the table first" : "there is no such type";
    return -1;
  }
  if (const char *wrong = refusal(*content)) {
    why = string("a value of the type ") + content->name + " can't be in a prototype: it " + wrong;
    return -1;
  }
  OpDef op;
  op.name = make_op_name(view(content->name));
  op.inputs.append(InputDef{"content", type, false, Value()});
  op.inputs.append(InputDef{"before", connector, true, Value()});
  op.outputs.append(OutputDef{"prototype", proto});
  op.params.append(ParamDef{"connectors", connector, false, Value()});
  op.fn = proto_make;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why);
}

} // namespace ubertopo::proc
