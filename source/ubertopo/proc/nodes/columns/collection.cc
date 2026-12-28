#include "ubertopo/proc/nodes/columns/collection.h"

#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/proc/value/sort_ids.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ubertopo::proc {

/* Whole arrays are hashed as bytes, which takes a quarter of the time that number by number does. litestl is
 * for little-endian hosts only, so they are the same everywhere. */
static_assert(sizeof(Hash128) == 16);

template <typename T> static void hash_array(Hasher128 &h, const Vector<T, 1> &v)
{
  h.u64(v.size());
  if (v.size() > 0) {
    h.raw_bytes(v.data(), v.size() * sizeof(T));
  }
}

const char *cell_type_name(CellType type)
{
  constexpr const char *kNames[] = {"bool", "int",  "float", "string", "vec2",
                                    "vec3", "vec4", "ref",   "frame",  "prototype"};
  return kNames[int(type)];
}

int cell_numbers(CellType type)
{
  switch (type) {
  case CellType::Float:
    return 1;
  case CellType::Vec2:
    return 2;
  case CellType::Vec3:
    return 3;
  case CellType::Vec4:
    return 4;
  case CellType::Frame:
    return kMaxCellNumbers;
  default:
    return 0;
  }
}

/* ---- IdArray ---- */

IdArray::IdArray(Vector<Hash128, 1> values, Kind kind) : values_(std::move(values)), kind_(kind)
{
  values_.contract();
  const Hash128 *begin = values_.data(), *end = begin + values_.size();
  if (kind == Kind::Ids && std::adjacent_find(begin, end, std::greater_equal<>()) != end) {
    sorted_ = values_;
    sort_ids_once(sorted_);
    sorted_.contract();
  }
  Hasher128 h(ident::tag::ProcColumn);
  h.str("ids");
  hash_array(h, values_);
  hash_ = h.finish();
}

int64_t IdArray::bytes() const
{
  return kBlockBytes + int64_t(sizeof(IdArray)) + exact_bytes(values_) + exact_bytes(sorted_);
}

IdArrayPtr make_ids(Vector<Hash128, 1> values)
{
  return IdArrayPtr(litestl::alloc::New<IdArray>("proc ids", std::move(values)));
}

IdArrayPtr make_draw_keys(Vector<Hash128, 1> values)
{
  return IdArrayPtr(litestl::alloc::New<IdArray>("proc ids", std::move(values), IdArray::Kind::DrawKeys));
}

void list_elements(const IdArray &ids, IdList &out)
{
  if (ids.has_order() && ids.sorted().size() == size_t(ids.size())) {
    out.ready_elements.append(IdList::Ready{ids.sorted(), std::span(ids.all().data(), ids.all().size())});
    return;
  }
  /* an id that is there twice is an error, which the evaluator finds */
  for (const PersistentId &id : ids.all()) {
    out.element(id);
  }
}

void list_mentions(const IdArray &ids, IdList &out)
{
  if (!ids.has_order()) {
    for (const PersistentId &id : ids.all()) {
      out.mention(id);
    }
    return;
  }
  std::span<const PersistentId> sorted = ids.sorted();
  if (!sorted.empty() && sorted.front() == ident::kNoId) {
    sorted = sorted.subspan(1);
  }
  if (!sorted.empty()) {
    out.ready_mentions.append(sorted);
  }
}

RowMap match_rows(const IdArray &ids, const IdArray &rows)
{
  RowMap out;
  const int count = ids.size();
  out.same = &ids == &rows ||
             (count == rows.size() && (count == 0 || !memcmp(ids.all().data(), rows.all().data(), size_t(count) * 16)));
  if (out.same) {
    return out;
  }
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(rows.size()));
  for (int row = 0; row < rows.size(); row++) {
    places.insert(rows[row], row);
  }
  out.at.reserve_exact(size_t(count));
  for (int i = 0; i < count; i++) {
    const int *row = places.lookup_ptr(ids[i]);
    if (!row) {
      out.missing = i;
      return out;
    }
    out.at.append(*row);
  }
  return out;
}

/* ---- Cells ---- */

int64_t Cells::bytes() const
{
  return kBlockBytes + int64_t(sizeof(Cells)) + exact_bytes(flags_) + exact_bytes(wholes_) + exact_bytes(numbers_) +
         exact_bytes(text_) + exact_bytes(ends_) + exact_bytes(prototypes_) + exact_bytes(places_) +
         (refs_ ? refs_->bytes() : 0);
}

CellsBuilder::CellsBuilder(CellType type, int rows) : cells_(type)
{
  const size_t count = size_t(rows);
  switch (type) {
  case CellType::Bool:
    cells_.flags_.reserve_exact(count);
    break;
  case CellType::Int:
    cells_.wholes_.reserve_exact(count);
    break;
  case CellType::String:
    cells_.ends_.reserve_exact(count);
    break;
  case CellType::Ref:
    refs_.reserve_exact(count);
    break;
  case CellType::Prototype:
    cells_.places_.reserve_exact(count);
    break;
  default:
    cells_.numbers_.reserve_exact(count * size_t(cell_numbers(type)));
    break;
  }
}

void CellsBuilder::add_vector(const double *v)
{
  for (int c = 0; c < cell_numbers(cells_.type_); c++) {
    cells_.numbers_.append(v[c]);
  }
}

void CellsBuilder::add_text(std::string_view v)
{
  const int64_t size = int64_t(cells_.text_.size());
  too_long_ = too_long_ || int64_t(v.size()) > kMaxColumnText - size;
  if (!too_long_ && !v.empty()) {
    cells_.text_.concat(std::span<const char>(v.data(), v.size()));
  }
  cells_.ends_.append(uint32_t(cells_.text_.size()));
}

uint32_t CellsBuilder::place_of(const ObjectPtr &prototype)
{
  const Hash128 hash = as_prototype(*prototype).hash();
  if (const uint32_t *known = places_.lookup_ptr(hash)) {
    return *known;
  }
  const uint32_t place = uint32_t(cells_.prototypes_.size());
  cells_.prototypes_.append(prototype);
  places_.insert(hash, place);
  return place;
}

void CellsBuilder::add_prototype(const ObjectPtr &v)
{
  cells_.places_.append(place_of(v));
}

void CellsBuilder::add_rows(const Cells &from, const Vector<int, 1> &rows)
{
  switch (from.type_) {
  case CellType::Bool:
    for (const int row : rows) {
      cells_.flags_.append(from.flags_[row]);
    }
    break;
  case CellType::Int:
    for (const int row : rows) {
      cells_.wholes_.append(from.wholes_[row]);
    }
    break;
  case CellType::String:
    for (const int row : rows) {
      add_text(from.text(row));
    }
    break;
  case CellType::Ref:
    for (const int row : rows) {
      refs_.append((*from.refs_)[row]);
    }
    break;
  case CellType::Prototype: {
    /* each prototype is looked up once, however many rows have it */
    constexpr uint32_t kNotYet = UINT32_MAX;
    Vector<uint32_t, 1> places;
    places.resize(from.prototypes_.size());
    for (uint32_t &place : places) {
      place = kNotYet;
    }
    for (const int row : rows) {
      const uint32_t old = from.places_[row];
      if (places[old] == kNotYet) {
        places[old] = place_of(from.prototypes_[old]);
      }
      cells_.places_.append(places[old]);
    }
    break;
  }
  default: {
    const int count = cell_numbers(from.type_);
    for (const int row : rows) {
      for (int c = 0; c < count; c++) {
        cells_.numbers_.append(from.numbers_[row * count + c]);
      }
    }
  }
  }
}

CellsPtr CellsBuilder::finish(string &why)
{
  if (too_long_) {
    static_assert(kMaxColumnText == 268435456);
    why = "the strings of a column can't have more than 268435456 bytes together";
    return CellsPtr();
  }
  for (const double v : cells_.numbers_) {
    if (!std::isfinite(v)) {
      why = "a number in a column isn't finite";
      return CellsPtr();
    }
  }
  Cells &out = cells_;
  out.flags_.contract();
  out.wholes_.contract();
  out.numbers_.contract();
  out.text_.contract();
  out.ends_.contract();
  out.prototypes_.contract();
  out.places_.contract();
  Hasher128 h(ident::tag::ProcColumn);
  h.str("cells").str(cell_type_name(out.type_));
  switch (out.type_) {
  case CellType::Bool:
    out.size_ = int(out.flags_.size());
    hash_array(h, out.flags_);
    break;
  case CellType::Int:
    out.size_ = int(out.wholes_.size());
    hash_array(h, out.wholes_);
    break;
  case CellType::String:
    out.size_ = int(out.ends_.size());
    hash_array(h, out.ends_);
    hash_array(h, out.text_);
    break;
  case CellType::Ref:
    out.size_ = int(refs_.size());
    out.refs_ = make_ids(std::move(refs_));
    h.h128(out.refs_->hash());
    break;
  case CellType::Prototype: {
    out.size_ = int(out.places_.size());
    Vector<Hash128, 1> hashes;
    hashes.reserve_exact(out.places_.size());
    for (const uint32_t place : out.places_) {
      hashes.append(as_prototype(*out.prototypes_[place]).hash());
    }
    hash_array(h, hashes);
    break;
  }
  default:
    out.size_ = int(out.numbers_.size()) / cell_numbers(out.type_);
    hash_array(h, out.numbers_);
  }
  out.hash_ = h.finish();
  return CellsPtr(litestl::alloc::New<Cells>("proc cells", std::move(cells_)));
}

CellsPtr take_rows(const CellsPtr &cells, const RowMap &rows, string &why)
{
  if (rows.same) {
    return cells;
  }
  CellsBuilder b(cells->type(), int(rows.at.size()));
  b.add_rows(*cells, rows.at);
  return b.finish(why);
}

/* ---- Collection ---- */

Rows::Rows(int rows)
{
  ids_.reserve_exact(size_t(rows));
  draw_keys_.reserve_exact(size_t(rows));
}

Collection::Collection(Rows rows)
    : ids_(make_ids(std::move(rows.ids_))), draw_keys_(make_draw_keys(std::move(rows.draw_keys_)))
{
}

/* Where the column is, or where it would be. */
int Collection::place_of(std::string_view name) const
{
  int from = 0, to = int(columns_.size());
  while (from < to) {
    const int middle = (from + to) / 2;
    if (view(columns_[middle].name) < name) {
      from = middle + 1;
    }
    else {
      to = middle;
    }
  }
  return from;
}

const Cells *Collection::find(std::string_view name) const
{
  const int at = place_of(name);
  return at < int(columns_.size()) && view(columns_[at].name) == name ? columns_[at].cells.get() : nullptr;
}

void Collection::set(std::string_view name, CellsPtr cells)
{
  const int at = place_of(name);
  if (find(name)) {
    columns_[at].cells = std::move(cells);
    return;
  }
  columns_.append(Column{make_string(name), std::move(cells)});
  for (int i = int(columns_.size()) - 1; i > at; i--) {
    std::swap(columns_[i], columns_[i - 1]);
  }
}

bool Collection::remove(std::string_view name)
{
  if (!find(name)) {
    return false;
  }
  columns_.remove_at(place_of(name));
  return true;
}

Collection Collection::some_rows(const Vector<int, 1> &rows) const
{
  Rows kept(int(rows.size()));
  for (const int row : rows) {
    kept.add((*ids_)[row], (*draw_keys_)[row]);
  }
  Collection out(std::move(kept));
  for (const Column &c : columns_) {
    CellsBuilder b(c.cells->type(), int(rows.size()));
    b.add_rows(*c.cells, rows);
    string why; /* fewer strings than before, and the same numbers */
    out.columns_.append(Column{c.name, b.finish(why)});
  }
  return out;
}

int64_t Collection::bytes() const
{
  int64_t sum = kBlockBytes + int64_t(sizeof(Collection)) + heap_bytes(columns_);
  for (const Column &c : columns_) {
    sum += heap_bytes(c.name);
  }
  return sum;
}

int64_t ColumnValues::bytes() const
{
  return kBlockBytes + int64_t(sizeof(ColumnValues));
}

bool add_collection_types(OpTable &table, string &why)
{
  TypeDef coll, column;
  coll.name = kCollType;
  coll.fns = coll_fns();
  column.name = kColumnType;
  column.fns = column_fns();
  return table.add_type(std::move(coll), why) >= 0 && table.add_type(std::move(column), why) >= 0;
}

} // namespace ubertopo::proc
