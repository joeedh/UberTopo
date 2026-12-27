#include "ubertopo/proc/value/grid.h"

#include <cmath>

namespace ubertopo::proc {

/* As one block of bytes: number by number takes four times as long. litestl is for little-endian hosts
 * only (util/hash128.h), so the bytes are the same everywhere. */
static Hash128 hash_grid(int64_t rows, int64_t columns, const Vector<double, 1> &samples)
{
  Hasher128 h(ident::tag::ProcGrid);
  h.i64(rows).i64(columns);
  if (samples.size() > 0) {
    h.raw_bytes(&samples[0], samples.size() * sizeof(double));
  }
  return h.finish();
}

Hash128 empty_grid_hash()
{
  return hash_grid(0, 0, {});
}

ValueFault check_grid_size(int64_t rows, int64_t columns)
{
  if (rows < 0 || columns < 0 || (rows == 0) != (columns == 0)) {
    return ValueFault::WrongType;
  }
  /* each of them first, so that the product can't overflow */
  const bool fits = rows <= kMaxGridSamples && columns <= kMaxGridSamples && rows * columns <= kMaxGridSamples;
  return fits ? ValueFault::Ok : ValueFault::TooLarge;
}

const char *grid_size_text(ValueFault fault)
{
  static_assert(kMaxGridSamples == 16777216);
  switch (fault) {
  case ValueFault::Ok:
  case ValueFault::NotFinite:
    break;
  case ValueFault::WrongType:
    return "a grid needs both rows and columns, or neither";
  case ValueFault::TooLarge:
    return "a grid can't have more than 16777216 samples";
  }
  return "";
}

GridPtr Grid::make(int64_t rows, int64_t columns, Vector<double, 1> samples, string &why)
{
  why = string();
  if (const ValueFault fault = check_grid_size(rows, columns); fault != ValueFault::Ok) {
    why = grid_size_text(fault);
    return GridPtr();
  }
  if (samples.size() != size_t(rows * columns)) {
    why = "the number of samples isn't rows times columns";
    return GridPtr();
  }
  for (const double v : samples) {
    if (!std::isfinite(v)) {
      why = "a sample isn't finite";
      return GridPtr();
    }
  }
  const Hash128 hash = hash_grid(rows, columns, samples);
  return GridPtr(
      litestl::alloc::New<Grid>("proc grid", Token(), int(rows), int(columns), std::move(samples), hash));
}

Value grid_value(TypeId type, const GridPtr &grid)
{
  Value v;
  v.type = type;
  if (grid) {
    v.grid = GridName{grid->hash(), grid->rows(), grid->columns()};
    v.object = ObjectPtr(grid.get());
  }
  return v;
}

Value grid_value(TypeId type, const GridName &name)
{
  Value v;
  v.type = type;
  v.grid = name;
  return v;
}

ValueFault check_grid(const Value &v, const char *&why)
{
  const ValueFault size = check_grid_size(v.grid.rows, v.grid.columns);
  if (size != ValueFault::Ok) {
    why = grid_size_text(size);
    return size;
  }
  if (v.grid.empty() && v.grid.hash != Hash128() && v.grid.hash != empty_grid_hash()) {
    why = "the grid has no samples, and the hash of one that has some";
    return ValueFault::WrongType;
  }
  const Grid *grid = as_grid(v.object.get());
  if (!grid && !v.grid.empty() && grid_in_text(v.grid)) {
    why = "a grid of at most 4096 samples has to come with them";
    return ValueFault::WrongType;
  }
  if (grid && (grid->rows() != v.grid.rows || grid->columns() != v.grid.columns || grid->hash() != grid_hash(v))) {
    why = "the value names another grid than the one it holds";
    return ValueFault::WrongType;
  }
  return ValueFault::Ok;
}

} // namespace ubertopo::proc
