#pragma once

/* The value types `coll` and `column` (docs/plans/2026-12-23-evaluator-core/collections.md).
 *
 * A collection has rows, each with a persistent id and a draw key, and named columns. A column on its own
 * knows the ids of its rows, so an op matches the two by id. Rows keep the order in which an op made
 * them: it is part of the value, but no op may make an id from a row's place.
 *
 * The ids, the draw keys and the cells of each column are counted objects that nobody changes. So a
 * collection with one more column shares everything else with the one it came from. */

#include "ubertopo/proc/graph/op_table.h"

#include <span>

namespace ubertopo::proc {

inline constexpr const char *kCollType = "coll";
inline constexpr const char *kColumnType = "column";

/** Rows in a collection, whatever RunLimits::max_ids says. */
inline constexpr int kMaxRows = 1 << 26;
/** Bytes that the strings of one column have together. */
inline constexpr int64_t kMaxColumnText = int64_t(1) << 28;

/** The numbers are part of the saved form. */
enum class CellType : uint8_t {
  Bool,
  Int,
  Float,
  String,
  Vec2,
  Vec3,
  Vec4,
  Ref,
  /** A position and a turn (nodes/frame.h). */
  Frame = 8,
  /** A part that can be placed many times (nodes/prototype.h). */
  Prototype = 9,
};
/** `bool`, `int` …, `ref`, `frame`, `prototype`. */
const char *cell_type_name(CellType type);
/** How many numbers a cell has: 1 for Float, 2 to 4 for a vector, 7 for a frame, otherwise 0. */
int cell_numbers(CellType type);
inline constexpr int kMaxCellNumbers = 7;

/** The ids or the draw keys of rows, or what a column of refs has.
 *
 * Ids are also kept in sorted order, for the evaluator, which compares the ids that go into an op with those that come
 * out. The order is made at once and never changes, so an op may read a list from several threads, and bytes() is the
 * same at any time. Draw keys have no order, as nothing compares them. */
class IdArray : public Object {
public:
  enum class Kind : uint8_t { Ids, DrawKeys };
  explicit IdArray(Vector<Hash128, 1> values, Kind kind = Kind::Ids);
  int size() const
  {
    return int(values_.size());
  }
  Hash128 operator[](int row) const
  {
    return values_[row];
  }
  const Vector<Hash128, 1> &all() const
  {
    return values_;
  }
  /** False for draw keys. */
  bool has_order() const
  {
    return kind_ == Kind::Ids;
  }
  /** Every id once, going up, the null id too if there is one. Only if has_order(). */
  std::span<const Hash128> sorted() const
  {
    const Vector<Hash128, 1> &ids = sorted_.size() > 0 ? sorted_ : values_;
    return std::span<const Hash128>(ids.data(), ids.size());
  }
  Hash128 hash() const
  {
    return hash_;
  }
  /** With the sorted list: up to 16 bytes more for each id. */
  int64_t bytes() const;

private:
  Vector<Hash128, 1> values_;
  /* Empty if values_ is that list itself. */
  Vector<Hash128, 1> sorted_;
  Hash128 hash_;
  Kind kind_;
};
using IdArrayPtr = Shared<const IdArray>;
IdArrayPtr make_ids(Vector<Hash128, 1> values);
IdArrayPtr make_draw_keys(Vector<Hash128, 1> values);

/** For TypeFns::ids: the ids of the rows or points @p ids as elements of the value. */
void list_elements(const IdArray &ids, IdList &out);
/** For TypeFns::ids: the ids @p ids, of which any can be null or there twice, as mentions. */
void list_mentions(const IdArray &ids, IdList &out);

/** The values of a column, all of one type. */
class Cells : public Object {
public:
  CellType type() const
  {
    return type_;
  }
  int size() const
  {
    return size_;
  }
  bool boolean(int row) const
  {
    return flags_[row] != 0;
  }
  int64_t whole(int row) const
  {
    return wholes_[row];
  }
  /** Of a float, or component @p c of a vector or a frame. */
  double number(int row, int c = 0) const
  {
    return numbers_[row * cell_numbers(type_) + c];
  }
  /** Of an int, as the nearest double, or of a float. */
  double as_float(int row) const
  {
    return type_ == CellType::Int ? double(wholes_[row]) : numbers_[row];
  }
  std::string_view text(int row) const
  {
    const uint32_t from = row > 0 ? ends_[row - 1] : 0;
    return std::string_view(text_.data() + from, ends_[row] - from);
  }
  /** Of a ref. The null id names nothing. */
  const IdArrayPtr &refs() const
  {
    return refs_;
  }
  /** Of prototypes: each different one once, in the order in which the rows use them first. All are used. */
  const Vector<ObjectPtr, 1> &prototypes() const
  {
    return prototypes_;
  }
  /** Of a prototype: where the row's is in prototypes(). */
  int place(int row) const
  {
    return int(places_[row]);
  }
  /** Of prototypes: over that of each row, so the order of prototypes() isn't in it. */
  Hash128 hash() const
  {
    return hash_;
  }
  /** Without the prototypes, which are parts of the value (TypeFns::parts). */
  int64_t bytes() const;

private:
  friend class CellsBuilder;
  explicit Cells(CellType type) : type_(type) {}
  CellType type_;
  int size_ = 0;
  Hash128 hash_;
  Vector<uint8_t, 1> flags_;
  Vector<int64_t, 1> wholes_;
  Vector<double, 1> numbers_;
  /* the strings one after the other, and where each ends */
  Vector<char, 1> text_;
  Vector<uint32_t, 1> ends_;
  IdArrayPtr refs_;
  Vector<ObjectPtr, 1> prototypes_;
  Vector<uint32_t, 1> places_;
};
using CellsPtr = Shared<const Cells>;

/** Which row of one collection each row of another is. */
struct RowMap {
  /** True if both collections have the same ids in the same order, so that every row maps to the same index. */
  bool same = false;
  Vector<int, 1> at;
  /** The first row that isn't there, or -1. */
  int missing = -1;

  int operator[](int row) const
  {
    return same ? row : at[row];
  }
};
/** Finds each of @p ids among @p rows, whose ids are all different. Equal lists are found without a map. */
RowMap match_rows(const IdArray &ids, const IdArray &rows);

/** Makes the values of a column, row by row. Each add function is for its type of column. */
class CellsBuilder {
public:
  CellsBuilder(CellType type, int rows);
  void add_bool(bool v)
  {
    cells_.flags_.append(v ? 1 : 0);
  }
  void add_int(int64_t v)
  {
    cells_.wholes_.append(v);
  }
  void add_float(double v)
  {
    cells_.numbers_.append(v);
  }
  /** As many numbers as the type has. */
  void add_vector(const double *v);
  void add_text(std::string_view v);
  void add_ref(PersistentId v)
  {
    refs_.append(v);
  }
  /** @p v is a Prototype (nodes/prototype.h). One that is equal to an earlier one isn't kept twice. */
  void add_prototype(const ObjectPtr &v);
  /** The rows @p rows of @p from, in that order. @p from has this builder's type. */
  void add_rows(const Cells &from, const Vector<int, 1> &rows);
  /** Null, with a reason, if a number isn't finite or if the strings are too long together. The builder
   * can't be used after it. */
  CellsPtr finish(string &why);

private:
  uint32_t place_of(const ObjectPtr &prototype);
  Cells cells_;
  Vector<PersistentId, 1> refs_;
  /* where each prototype is in the list, by its hash */
  litestl::util::Map<Hash128, uint32_t, 1> places_;
  bool too_long_ = false;
};

/** The rows of @p cells that @p rows names. The same object if those are all in their order. */
CellsPtr take_rows(const CellsPtr &cells, const RowMap &rows, string &why);

/** What a collection is made from. A row can't be added without its draw key. */
class Rows {
public:
  explicit Rows(int rows = 0);
  /** @p id is OpCall::make_id()'s, or the document's. @p draw_key is what random ops draw from: it may
   * depend neither on a depth nor on a NodeId, and so not on an id from make_id(). Otherwise two instances of a
   * group with one seed would differ. */
  void add(PersistentId id, Hash128 draw_key)
  {
    ids_.append(id);
    draw_keys_.append(draw_key);
  }
  int size() const
  {
    return int(ids_.size());
  }

private:
  friend class Collection;
  Vector<PersistentId, 1> ids_;
  Vector<Hash128, 1> draw_keys_;
};

/** The value of the type `coll`. */
class Collection : public Object {
public:
  struct Column {
    string name;
    CellsPtr cells;
  };
  explicit Collection(Rows rows);

  int size() const
  {
    return ids_->size();
  }
  const IdArrayPtr &ids() const
  {
    return ids_;
  }
  const IdArrayPtr &draw_keys() const
  {
    return draw_keys_;
  }
  /** By name, as bytes compare. */
  const Vector<Column, 1> &columns() const
  {
    return columns_;
  }
  /** Null if there is no such column. */
  const Cells *find(std::string_view name) const;
  /** Adds the column, or replaces the one with that name. @p cells has as many rows as the collection. */
  void set(std::string_view name, CellsPtr cells);
  /** Takes the column out. False if there is none with that name. */
  bool remove(std::string_view name);
  /** Some of its rows with all columns, in the order of @p rows, which names none twice. */
  Collection some_rows(const Vector<int, 1> &rows) const;
  /** Without the ids, the draw keys and the cells, which are its parts (TypeFns::parts). */
  int64_t bytes() const;

private:
  friend struct CollectionForm;
  Collection(IdArrayPtr ids, IdArrayPtr draw_keys) : ids_(std::move(ids)), draw_keys_(std::move(draw_keys)) {}
  int place_of(std::string_view name) const;

  IdArrayPtr ids_, draw_keys_;
  Vector<Column, 1> columns_;
};

/** The value of the type `column`. */
class ColumnValues : public Object {
public:
  /** One of @p cells for each of @p rows. */
  ColumnValues(IdArrayPtr rows, CellsPtr cells) : rows_(std::move(rows)), cells_(std::move(cells)) {}
  const IdArrayPtr &rows() const
  {
    return rows_;
  }
  const Cells &cells() const
  {
    return *cells_;
  }
  const CellsPtr &shared_cells() const
  {
    return cells_;
  }
  /** Without the rows and the cells, which are its parts. */
  int64_t bytes() const;

private:
  IdArrayPtr rows_;
  CellsPtr cells_;
};

/** The ids of the rows are the value's elements, and those in columns of refs are mentions. The ids inside a prototype
 * are neither: groups leave them as they are. */
TypeFns coll_fns();
/** All ids are mentions, those of the rows too. */
TypeFns column_fns();

/** Adds both types. */
bool add_collection_types(OpTable &table, string &why);

} // namespace ubertopo::proc
