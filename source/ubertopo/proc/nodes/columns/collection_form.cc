/* The TypeFns of `coll` and `column`: their hash, their ids, their parts, and the form in which a state saves them. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/proc/nodes/place/prototype.h"

#include "litestl/io/bytes.h"
#include "litestl/util/set.h"

#include <cmath>

namespace ubertopo::proc {

using litestl::io::ByteReader;
using litestl::io::ByteWriter;

/** The parts that a Collection has no other way to be made from. */
struct CollectionForm {
  static Collection make(IdArrayPtr ids, IdArrayPtr draw_keys)
  {
    return Collection(std::move(ids), std::move(draw_keys));
  }
};

/* ---- Renaming ---- */

static IdArrayPtr rename_ids(const IdArray &ids, const IdMap &map)
{
  Vector<PersistentId, 1> out;
  out.reserve_exact(size_t(ids.size()));
  for (const PersistentId &id : ids.all()) {
    out.append(map(id));
  }
  return make_ids(std::move(out));
}

static CellsPtr rename_cells(const CellsPtr &cells, const IdMap &map)
{
  if (cells->type() != CellType::Ref) {
    return cells;
  }
  CellsBuilder b(CellType::Ref, cells->size());
  for (const PersistentId &id : cells->refs()->all()) {
    b.add_ref(map(id));
  }
  string why;
  return b.finish(why);
}

static void mention_refs(const Cells &cells, IdList &out)
{
  if (cells.type() == CellType::Ref) {
    for (const PersistentId &id : cells.refs()->all()) {
      out.mention(id);
    }
  }
}

/* ---- Bytes ---- */

static void write_ids(ByteWriter &w, const IdArray &ids)
{
  w.put(ids.all().data(), size_t(ids.size()) * sizeof(PersistentId));
}

/* A column of prototypes: their number, each as a string of bytes, and then for each row the place of its own. */
static void write_prototypes(ByteWriter &w, const Cells &cells)
{
  w.u64(cells.prototypes().size());
  for (const ObjectPtr &prototype : cells.prototypes()) {
    string bytes;
    proto_fns().write(*prototype, bytes);
    w.str(view(bytes));
  }
  for (int row = 0; row < cells.size(); row++) {
    w.u32(uint32_t(cells.place(row)));
  }
}

static void write_cells(ByteWriter &w, const Cells &cells)
{
  w.u8(uint8_t(cells.type()));
  if (cells.type() == CellType::Prototype) {
    return write_prototypes(w, cells);
  }
  for (int row = 0; row < cells.size(); row++) {
    switch (cells.type()) {
    case CellType::Bool:
      w.u8(cells.boolean(row));
      break;
    case CellType::Int:
      w.i64(cells.whole(row));
      break;
    case CellType::String:
      w.str(cells.text(row));
      break;
    case CellType::Ref:
      return write_ids(w, *cells.refs());
    default:
      for (int c = 0; c < cell_numbers(cells.type()); c++) {
        const double v = cells.number(row, c);
        w.put(&v, sizeof(v));
      }
    }
  }
}

static void append_bytes(const ByteWriter &w, string &out)
{
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

/* @p each is what a row takes at least, so that no more is allocated than the bytes could be worth. */
static bool read_count(ByteReader &r, size_t each, int &rows, string &why)
{
  const uint64_t count = r.u64();
  if (r.failed() || count > uint64_t(kMaxRows) || count > r.remaining() / each) {
    why = "it has fewer bytes than its rows need";
    return false;
  }
  rows = int(count);
  return true;
}

static IdArrayPtr read_ids(ByteReader &r, int rows)
{
  Vector<PersistentId, 1> ids;
  ids.reserve_exact(size_t(rows));
  for (int i = 0; i < rows; i++) {
    PersistentId id;
    r.get(&id, sizeof(id));
    ids.append(id);
  }
  return make_ids(std::move(ids));
}

/* The ids of rows, of which each has one of its own. */
static bool check_rows(const IdArray &ids, string &why)
{
  litestl::util::Set<PersistentId> seen;
  for (const PersistentId &id : ids.all()) {
    if (id == ident::kNoId) {
      why = "a row has no id";
      return false;
    }
    if (!seen.add(id)) {
      why = "two rows have one id";
      return false;
    }
  }
  return true;
}

/* It accepts only the form that write_prototypes() gives, or two texts could have one hash. */
static CellsPtr read_prototypes(ByteReader &r, const ReadContext &from, int rows, string &why)
{
  const uint64_t count = r.u64();
  if (r.failed() || count > uint64_t(rows) || count > r.remaining() / 8) {
    why = "a column has more prototypes than rows, or fewer bytes than they need";
    return CellsPtr();
  }
  Vector<ObjectPtr, 1> prototypes;
  litestl::util::Set<Hash128> seen;
  for (uint64_t i = 0; i < count; i++) {
    const std::string_view bytes = r.str();
    if (r.failed()) {
      why = "a prototype goes beyond the end";
      return CellsPtr();
    }
    ObjectPtr prototype = proto_fns().read(from, bytes, why);
    if (!prototype) {
      return CellsPtr();
    }
    if (!seen.add(as_prototype(*prototype).hash())) {
      why = "two prototypes of a column are equal";
      return CellsPtr();
    }
    prototypes.append(std::move(prototype));
  }
  if (r.remaining() / 4 < size_t(rows)) {
    why = "a column has fewer bytes than its rows need";
    return CellsPtr();
  }
  CellsBuilder b(CellType::Prototype, rows);
  uint32_t used = 0;
  for (int row = 0; row < rows; row++) {
    const uint32_t place = r.u32();
    if (place > used || place >= count) {
      why = "a row has a prototype that isn't there, or they aren't in the order of their first use";
      return CellsPtr();
    }
    used += place == used;
    b.add_prototype(prototypes[int(place)]);
  }
  if (used != count) {
    why = "a column has a prototype that no row uses";
    return CellsPtr();
  }
  return b.finish(why);
}

static CellsPtr read_cells(ByteReader &r, const ReadContext &from, int rows, string &why)
{
  const uint8_t number = r.u8();
  if (r.failed() || number > uint8_t(CellType::Prototype)) {
    why = "a column has a type that isn't known";
    return CellsPtr();
  }
  const CellType type = CellType(number);
  if (type == CellType::Prototype) {
    return read_prototypes(r, from, rows, why);
  }
  const int numbers = cell_numbers(type);
  const size_t each = numbers > 0 ? size_t(numbers) * 8 : type == CellType::Bool ? 1 : type == CellType::Ref ? 16 : 8;
  if (r.remaining() / each < size_t(rows)) {
    why = "a column has fewer bytes than its rows need";
    return CellsPtr();
  }
  CellsBuilder b(type, rows);
  for (int row = 0; row < rows; row++) {
    switch (type) {
    case CellType::Bool: {
      const uint8_t v = r.u8();
      if (v > 1) {
        why = "a bool is neither 0 nor 1";
        return CellsPtr();
      }
      b.add_bool(v != 0);
      break;
    }
    case CellType::Int:
      b.add_int(r.i64());
      break;
    case CellType::String:
      b.add_text(r.str());
      break;
    case CellType::Ref: {
      PersistentId id;
      r.get(&id, sizeof(id));
      b.add_ref(id);
      break;
    }
    case CellType::Frame: {
      Frame f;
      r.get(f.at, sizeof(f.at));
      r.get(f.turn, sizeof(f.turn));
      if (!has_one_form(f)) {
        why = "a frame isn't in its one form";
        return CellsPtr();
      }
      add_frame(b, f);
      break;
    }
    default: {
      double v[kMaxCellNumbers];
      r.get(v, size_t(numbers) * sizeof(double));
      b.add_vector(v);
    }
    }
  }
  if (r.failed()) {
    why = "a string goes beyond the end";
    return CellsPtr();
  }
  return b.finish(why);
}

static bool read_columns(ByteReader &r, const ReadContext &from, Collection &out, string &why)
{
  /* a name's length and a type */
  const uint64_t columns = r.u64();
  if (r.failed() || columns > r.remaining() / 9) {
    why = "it has fewer bytes than its columns need";
    return false;
  }
  for (uint64_t i = 0; i < columns; i++) {
    const std::string_view name = r.str();
    if (r.failed()) {
      why = "the name of a column goes beyond the end";
      return false;
    }
    if (i > 0 && !(view(out.columns()[int(i) - 1].name) < name)) {
      why = "the columns aren't sorted by name";
      return false;
    }
    CellsPtr cells = read_cells(r, from, out.size(), why);
    if (!cells) {
      return false;
    }
    out.set(name, std::move(cells));
  }
  return true;
}

static bool check_end(const ByteReader &r, string &why)
{
  if (!r.at_end()) {
    why = "bytes are left over";
  }
  return r.at_end();
}

/* ---- The functions ---- */

static const Collection &as_coll(const Object &v)
{
  return static_cast<const Collection &>(v);
}
static const ColumnValues &as_column(const Object &v)
{
  return static_cast<const ColumnValues &>(v);
}

/* @p T is IdArray or Cells. The ids in a column of refs are in the bytes of its cells: nothing shares them. */
template <typename T> static Part part_of(const T &object)
{
  return Part{&object, [](const Object &v) { return static_cast<const T &>(v).bytes(); }};
}

/* The cells, and of a column of prototypes also each of them with its own parts. */
static void cells_parts(const Cells &cells, Vector<Part> &out)
{
  out.append(part_of(cells));
  const TypeFns fns = proto_fns();
  for (const ObjectPtr &prototype : cells.prototypes()) {
    out.append(Part{prototype.get(), fns.bytes});
    fns.parts(*prototype, out);
  }
}

TypeFns coll_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Collection &c = as_coll(v);
    h.h128(c.ids()->hash()).h128(c.draw_keys()->hash()).u64(c.columns().size());
    for (const Collection::Column &column : c.columns()) {
      h.str(view(column.name)).h128(column.cells->hash());
    }
  };
  f.ids = [](const Object &v, IdList &out) {
    const Collection &c = as_coll(v);
    for (const PersistentId &id : c.ids()->all()) {
      out.element(id);
    }
    for (const Collection::Column &column : c.columns()) {
      mention_refs(*column.cells, out);
    }
  };
  f.rename = [](const Object &v, const IdMap &map, string &) {
    const Collection &c = as_coll(v);
    Collection out = CollectionForm::make(rename_ids(*c.ids(), map), c.draw_keys());
    for (const Collection::Column &column : c.columns()) {
      out.set(view(column.name), rename_cells(column.cells, map));
    }
    return make_object(std::move(out));
  };
  f.write = [](const Object &v, string &out) {
    const Collection &c = as_coll(v);
    ByteWriter w;
    w.u64(uint64_t(c.size()));
    write_ids(w, *c.ids());
    write_ids(w, *c.draw_keys());
    w.u64(c.columns().size());
    for (const Collection::Column &column : c.columns()) {
      w.str(view(column.name));
      write_cells(w, *column.cells);
    }
    append_bytes(w, out);
  };
  f.read = [](const ReadContext &from, std::string_view bytes, string &why) {
    ByteReader r(bytes.data(), bytes.size());
    int rows = 0;
    if (!read_count(r, 32, rows, why)) {
      return ObjectPtr();
    }
    IdArrayPtr ids = read_ids(r, rows), draw_keys = read_ids(r, rows);
    if (!check_rows(*ids, why)) {
      return ObjectPtr();
    }
    Collection out = CollectionForm::make(std::move(ids), std::move(draw_keys));
    if (!read_columns(r, from, out, why) || !check_end(r, why)) {
      return ObjectPtr();
    }
    return make_object(std::move(out));
  };
  f.bytes = [](const Object &v) { return as_coll(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    const Collection &c = as_coll(v);
    out.append(part_of(*c.ids()));
    out.append(part_of(*c.draw_keys()));
    for (const Collection::Column &column : c.columns()) {
      cells_parts(*column.cells, out);
    }
  };
  return f;
}

TypeFns column_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    h.h128(as_column(v).rows()->hash()).h128(as_column(v).cells().hash());
  };
  f.ids = [](const Object &v, IdList &out) {
    for (const PersistentId &id : as_column(v).rows()->all()) {
      out.mention(id);
    }
    mention_refs(as_column(v).cells(), out);
  };
  f.rename = [](const Object &v, const IdMap &map, string &) {
    const ColumnValues &c = as_column(v);
    return make_object(ColumnValues(rename_ids(*c.rows(), map), rename_cells(c.shared_cells(), map)));
  };
  f.write = [](const Object &v, string &out) {
    const ColumnValues &c = as_column(v);
    ByteWriter w;
    w.u64(uint64_t(c.rows()->size()));
    write_ids(w, *c.rows());
    write_cells(w, c.cells());
    append_bytes(w, out);
  };
  f.read = [](const ReadContext &from, std::string_view bytes, string &why) {
    ByteReader r(bytes.data(), bytes.size());
    int rows = 0;
    if (!read_count(r, 16, rows, why)) {
      return ObjectPtr();
    }
    IdArrayPtr ids = read_ids(r, rows);
    if (!check_rows(*ids, why)) {
      return ObjectPtr();
    }
    CellsPtr cells = read_cells(r, from, rows, why);
    if (!cells || !check_end(r, why)) {
      return ObjectPtr();
    }
    return make_object(ColumnValues(std::move(ids), std::move(cells)));
  };
  f.bytes = [](const Object &v) { return as_column(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    out.append(part_of(*as_column(v).rows()));
    cells_parts(as_column(v).cells(), out);
  };
  return f;
}

} // namespace ubertopo::proc
