#pragma once

/* Grids of samples, such as the heights of a terrain (PD-012, PD-015;
 * docs/plans/2026-12-23-evaluator-core/grids.md).
 *
 * A grid is rows x columns of finite doubles, without ids. It is a counted object that nobody changes,
 * and only a value parameter can be one. A Value names it by hash and size and may not have the samples:
 * a text holds those of small grids only. A run gets the others from a DataSource (proc/value/data_source.h). */

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/proc/value/value.h"

namespace ubertopo::proc {

/** 4,096 x 4,096, which is 128 MB. */
inline constexpr int64_t kMaxGridSamples = int64_t(1) << 24;
/** A grid of up to so many samples has them in the values text, and a larger one never does (PD-015). */
inline constexpr int64_t kMaxGridInText = 4096;

class Grid;
using GridPtr = Shared<const Grid>;

class Grid : public Object {
  struct Token {
    explicit Token() = default;
  };

public:
  /** The only way to get a grid. @p samples go row by row. Null, with a reason, if a number isn't finite,
   * if there aren't rows x columns of them, or if the size is wrong (check_grid_size()). */
  static GridPtr make(int64_t rows, int64_t columns, Vector<double, 1> samples, string &why);

  /** For make(). */
  Grid(Token, int rows, int columns, Vector<double, 1> samples, Hash128 hash)
      : rows_(rows), columns_(columns), samples_(std::move(samples)), hash_(hash)
  {
  }
  Grid(const Grid &) = delete;
  Grid &operator=(const Grid &) = delete;

  int rows() const
  {
    return rows_;
  }
  int columns() const
  {
    return columns_;
  }
  double at(int row, int column) const
  {
    return samples_[row * columns_ + column];
  }
  /** Row by row. */
  const Vector<double, 1> &samples() const
  {
    return samples_;
  }
  /** Over the size and the bits of the samples, made once. The name of the type isn't in it, so one
   * file can serve two types. */
  Hash128 hash() const
  {
    return hash_;
  }
  /** An estimate of the memory it takes. */
  int64_t bytes() const
  {
    return kBlockBytes + int64_t(sizeof(Grid)) + heap_bytes(samples_);
  }

private:
  int rows_ = 0;
  int columns_ = 0;
  Vector<double, 1> samples_;
  Hash128 hash_;
};

/** The hash of the grid without samples, which has 0 rows and 0 columns. */
Hash128 empty_grid_hash();

/** Returns WrongType for a negative number or for exactly one zero among the numbers. TooLarge above
 * kMaxGridSamples. */
ValueFault check_grid_size(int64_t rows, int64_t columns);
/** Says what check_grid_size() found, for a message. */
const char *grid_size_text(ValueFault fault);
/** Of a correct size: whether the text has the samples. */
inline bool grid_in_text(const GridName &name)
{
  return name.rows * name.columns <= kMaxGridInText;
}

/** Value::object of a grid type: null if the value has no samples. */
inline const Grid *as_grid(const Object *object)
{
  return static_cast<const Grid *>(object);
}
Value grid_value(TypeId type, const GridPtr &grid);
/** Without the samples. */
Value grid_value(TypeId type, const GridName &name);
/** The hash that a value of a grid type names. */
inline Hash128 grid_hash(const Value &v)
{
  return v.grid.empty() ? empty_grid_hash() : v.grid.hash;
}
/** Whether the value of a grid type is one that a text can hold; @p why says what is wrong with it. Reads
 * no samples. */
ValueFault check_grid(const Value &v, const char *&why);

} // namespace ubertopo::proc
