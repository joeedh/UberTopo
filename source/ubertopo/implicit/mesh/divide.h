#pragma once

/** \file
 * The grid of the mesher, the space that closes a surface, and the blocks of 4 cells that may hold surface. */

#include <bit>
#include <cstdint>

#include "litestl/util/function.h"
#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/evaluator.h"

namespace ubertopo::implicit {

inline constexpr int32_t kCubeCells = 32; /* dividing begins with cubes of this size */
inline constexpr int32_t kBlockCells = 4;
inline constexpr int kLevels = 4;                 /* 32, 16, 8, 4 */
inline constexpr int32_t kMostCells = 1 << 20;    /* on an axis, so that a cell's key has 60 bits */
inline constexpr int64_t kMostCubes = 4'000'000;

/** Grid point i has the coordinate origin + i * cell. */
struct Grid {
  double origin[3];
  double cell;
  int32_t cells[3]; /* multiples of kBlockCells */

  double coordinate(int axis, int32_t i) const
  {
    return origin[axis] + i * cell;
  }
  int32_t cubes(int axis) const
  {
    return (cells[axis] + kCubeCells - 1) / kCubeCells;
  }
  int64_t cubes() const
  {
    return int64_t(cubes(0)) * cubes(1) * cubes(2);
  }
};

/** The first grid point on an axis, for a space that begins at @p lo. The shift isn't a whole number of cells, so that
 * faces at round coordinates don't lie exactly on grid points. */
inline double grid_origin(double lo, double cell)
{
  return lo - 1.5037 * cell;
}

/** The grid over a space, with more than a cell around it. False if it would be too large. */
bool make_grid(const double (&lo)[3], const double (&hi)[3], double cell, Grid &grid);

/** The box that a model has to lie in. */
struct Space {
  double lo[3], hi[3];

  /** From the side that is furthest inside, or whose plane is furthest away outside. Negative inside. */
  double distance(double x, double y, double z) const;
  /** Holds all values of distance() in @p box. */
  Interval distance(const Box &box) const;
};

/** A model that is cut off at its space: the larger one of its value and the distance outside the space. */
class ClosedModel {
public:
  /** Both must outlive it. */
  ClosedModel(const Model &model, const Space &space) : space_(space), evaluator_(model) {}

  struct Bound {
    bool may_hold_surface;
    bool needs_space; /* false: the model's value is the larger one in the whole box */
  };
  /** As Evaluator::bound(). */
  Bound bound(const Graph &graph, const Box &box);
  void shorten(Graph &child)
  {
    evaluator_.shorten(child);
  }

  /** Returns the first point whose value isn't a number, or -1. Outside the space a model needs no value: if it isn't a
   * number there, the distance is taken. */
  int values(const Graph &graph, bool needs_space, const double *x, const double *y, const double *z, int count,
             double *out);

  /** The model's value and the distance outside the space at one point. */
  void parts(const Graph &graph, double x, double y, double z, double &model, double &distance);

private:
  const Space &space_;
  Evaluator evaluator_;
};

/** Divides cubes of 32 cells down to blocks of 4. Each thread has one. */
class Divider {
public:
  /** @p first: the block's lowest cell. @p graph holds in the block, and 2e-4 cells around it. False ends the cube. */
  using BlockFunction =
      util::function_ref<bool(const int32_t (&first)[3], const Graph &graph, bool needs_space)>;

  Divider(const Model &model, const Space &space, const Grid &grid)
      : closed(model, space), whole_(model.graph()), grid_(grid)
  {
  }

  /** Calls @p block for each block of cube @p index that may hold surface, always in the same order. */
  void cube(int64_t index, BlockFunction block);

  ClosedModel closed;

private:
  bool divide(const Graph &graph, int level, const int32_t (&first)[3], BlockFunction block);

  const Graph &whole_;
  const Grid &grid_;
  Graph graphs_[kLevels];
};

/** Runs work(0) to work(count - 1), each on a thread of its own. The last one is the calling thread. */
void on_threads(int count, util::function_ref<void(int thread)> work);

/* ---- blocks with surface ---- */

inline constexpr int kCellsInBlock = kBlockCells * kBlockCells * kBlockCells;

/** Different for all cells of a grid, and larger if x, then y, then z is larger. */
inline uint64_t cell_key(int32_t x, int32_t y, int32_t z)
{
  return uint64_t(x) << 40 | uint64_t(y) << 20 | uint64_t(z);
}

/** A block in which the sign changes. Cell x, y, z of it has the number 16 x + 4 y + z.
 *
 * Corners of a cell are numbered x + 2 y + 4 z. Each grid edge belongs to the cell at its lower end. */
struct Block {
  int32_t first[3];
  int32_t first_crossing;     /* number of its first grid edge with a change of sign */
  uint64_t crossed[3];        /* those edges for each axis: a bit for each cell */
  uint8_t signs[kCellsInBlock]; /* a bit for each corner that is inside */

  /* Found later, by the parts of the mesher named here */
  uint8_t joined[kCellsInBlock]; /* join_faces(): a bit for each face whose inside corners are joined */
  uint8_t vertex[kCellsInBlock]; /* number_vertices(): its first vertex, counted from the block's first */
  int32_t first_vertex;

  static int cell(int x, int y, int z)
  {
    return (x * kBlockCells + y) * kBlockCells + z;
  }
  int32_t crossing_count() const
  {
    return std::popcount(crossed[0]) + std::popcount(crossed[1]) + std::popcount(crossed[2]);
  }
  int32_t crossing(int axis, int cell) const
  {
    int32_t number = first_crossing + std::popcount(crossed[axis] & ((uint64_t(1) << cell) - 1));
    for (int i = 0; i < axis; i++) {
      number += std::popcount(crossed[i]);
    }
    return number;
  }
};

/** Finds blocks by their place. */
class BlockMap {
public:
  explicit BlockMap(const util::Vector<Block> &blocks);

  /** The number of the block whose lowest cell this is, or -1. */
  int32_t find(int32_t x, int32_t y, int32_t z) const
  {
    const int32_t *found = map_.lookup_ptr(cell_key(x, y, z));
    return found ? *found : -1;
  }

private:
  util::Map<uint64_t, int32_t> map_;
};

struct CellPlace {
  int32_t block; /* -1: no surface there */
  int32_t cell;
};

/** The cells in and right beside one block. */
class Surroundings {
public:
  /** @p first: the block's lowest cell. The block itself may be one without surface. */
  Surroundings(const BlockMap &map, const int32_t (&first)[3]);

  /** Coordinates from the block's first cell, from -1 to 4. */
  CellPlace cell(int x, int y, int z);

private:
  const BlockMap &map_;
  const int32_t (&first_)[3];
  int32_t blocks_[27]; /* looked up when first needed */
};

} // namespace ubertopo::implicit
