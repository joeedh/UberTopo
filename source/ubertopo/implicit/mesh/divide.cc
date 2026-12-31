#include "ubertopo/implicit/mesh/divide.h"

#include <cmath>
#include <limits>
#include <thread>

namespace ubertopo::implicit {

/* Slopes are differences to points 1e-4 cells beside a crossing point, so a block's graph has to hold there too. */
static constexpr double kMargin = 2e-4;

bool make_grid(const double (&lo)[3], const double (&hi)[3], double cell, Grid &grid)
{
  grid.cell = cell;
  for (int i = 0; i < 3; i++) {
    grid.origin[i] = grid_origin(lo[i], cell);
    const double count = std::ceil((hi[i] + 1.5 * cell - grid.origin[i]) / cell) + 1;
    if (!(count <= kMostCells)) {
      return false;
    }
    grid.cells[i] = (int32_t(count) + kBlockCells - 1) / kBlockCells * kBlockCells;
  }
  return grid.cubes() <= kMostCubes;
}

double Space::distance(double x, double y, double z) const
{
  const double a = larger(lo[0] - x, x - hi[0]), b = larger(lo[1] - y, y - hi[1]), c = larger(lo[2] - z, z - hi[2]);
  return larger(larger(a, b), c);
}

Interval Space::distance(const Box &box) const
{
  /* The same subtractions as above, so rounding needs no allowance. */
  Interval all{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
  for (int i = 0; i < 3; i++) {
    all.lo = larger(all.lo, larger(lo[i] - box.hi[i], box.lo[i] - hi[i]));
    all.hi = larger(all.hi, larger(lo[i] - box.lo[i], box.hi[i] - hi[i]));
  }
  return all;
}

ClosedModel::Bound ClosedModel::bound(const Graph &graph, const Box &box)
{
  const Interval model = evaluator_.bound(graph, box), distance = space_.distance(box);
  const Interval both{larger(model.lo, distance.lo), larger(model.hi, distance.hi)};
  return {both.has_zero(), model.lo < distance.hi};
}

int ClosedModel::values(const Graph &graph, bool needs_space, const double *x, const double *y, const double *z,
                        int count, double *out)
{
  evaluator_.values(graph, x, y, z, count, out);
  if (needs_space) {
    constexpr double lowest = -std::numeric_limits<double>::infinity();
    for (int i = 0; i < count; i++) {
      const double distance = space_.distance(x[i], y[i], z[i]);
      /* Minus infinity stays inside the space. With the distance instead it would look like a slope. */
      const bool smaller = out[i] < distance && (out[i] != lowest || distance >= 0);
      if (smaller || (out[i] != out[i] && distance >= 0)) {
        out[i] = distance;
      }
    }
  }
  for (int i = 0; i < count; i++) {
    if (out[i] != out[i]) {
      return i;
    }
  }
  return -1;
}

void ClosedModel::parts(const Graph &graph, double x, double y, double z, double &model, double &distance)
{
  evaluator_.values(graph, &x, &y, &z, 1, &model);
  distance = space_.distance(x, y, z);
}

void Divider::cube(int64_t index, BlockFunction block)
{
  const int64_t b = grid_.cubes(1), c = grid_.cubes(2);
  const int32_t first[3] = {int32_t(index / (b * c)) * kCubeCells, int32_t(index / c % b) * kCubeCells,
                            int32_t(index % c) * kCubeCells};
  divide(whole_, 0, first, block);
}

bool Divider::divide(const Graph &graph, int level, const int32_t (&first)[3], BlockFunction block)
{
  const int32_t cells = kCubeCells >> level;
  const auto bound = closed.bound(graph, cube_box(grid_.origin, grid_.cell, first, cells, kMargin * grid_.cell));
  if (!bound.may_hold_surface) {
    return true;
  }
  Graph &shorter = graphs_[level];
  closed.shorten(shorter);
  if (cells == kBlockCells) {
    return block(first, shorter, bound.needs_space);
  }
  const int32_t half = cells / 2;
  for (int part = 0; part < 8; part++) {
    const int32_t p[3] = {first[0] + (part & 4 ? half : 0), first[1] + (part & 2 ? half : 0),
                          first[2] + (part & 1 ? half : 0)};
    if (p[0] < grid_.cells[0] && p[1] < grid_.cells[1] && p[2] < grid_.cells[2] &&
        !divide(shorter, level + 1, p, block)) {
      return false;
    }
  }
  return true;
}

void on_threads(int count, util::function_ref<void(int thread)> work)
{
  /* Not litestl's pool: a generator that runs on it would wait for its own workers. */
  util::Vector<std::thread> threads;
  for (int i = 0; i < count - 1; i++) {
    threads.append(std::thread([work, i] { work(i); }));
  }
  work(count - 1);
  for (std::thread &t : threads) {
    t.join();
  }
}

BlockMap::BlockMap(const util::Vector<Block> &blocks)
{
  map_.reserve(blocks.size());
  for (int32_t i = 0; i < int32_t(blocks.size()); i++) {
    const auto &first = blocks[i].first;
    map_.add(cell_key(first[0], first[1], first[2]), i);
  }
}

static constexpr int32_t kUnknown = -2;

Surroundings::Surroundings(const BlockMap &map, const Block &block) : map_(map), block_(block)
{
  for (int32_t &b : blocks_) {
    b = kUnknown;
  }
}

CellPlace Surroundings::cell(int x, int y, int z)
{
  const int at[3] = {x + kBlockCells, y + kBlockCells, z + kBlockCells};
  const int bx = at[0] / kBlockCells, by = at[1] / kBlockCells, bz = at[2] / kBlockCells;
  int32_t &block = blocks_[(bx * 3 + by) * 3 + bz];
  if (block == kUnknown) {
    const int32_t first[3] = {block_.first[0] + (bx - 1) * kBlockCells, block_.first[1] + (by - 1) * kBlockCells,
                              block_.first[2] + (bz - 1) * kBlockCells};
    block = first[0] < 0 || first[1] < 0 || first[2] < 0 ? -1 : map_.find(first[0], first[1], first[2]);
  }
  return {block, Block::cell(at[0] % kBlockCells, at[1] % kBlockCells, at[2] % kBlockCells)};
}

} // namespace ubertopo::implicit
