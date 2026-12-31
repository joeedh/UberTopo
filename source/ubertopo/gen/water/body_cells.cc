/* The cells of the body of water, and its bed. */

#include "ubertopo/gen/water/body_cells.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

/* ---- The cells ---- */

bool BodyCells::join(int a, int b, int &out) const
{
  if (a == 0 || b == 0) {
    out = a + b;
    return true;
  }
  out = rank_[a] <= rank_[b] ? a : b;
  return water_[a] == water_[b];
}

bool BodyCells::find_wet(const Water &water, CellConflict &conflict)
{
  const int gaps = kFine / steps_, nodes = water.fine_columns();
  const uint16_t *marks = water.marks().data();
  for (int row = 0; row < rows_; row++) {
    for (int column = 0; column < columns_; column++) {
      int source = 0;
      for (int r = 0; r <= gaps; r++) {
        const uint16_t *node = marks + size_t(row * gaps + r) * size_t(nodes) + column * gaps;
        for (int c = 0; c <= gaps; c++) {
          const int before = source;
          if (node[c] != 0 && node[c] != before && !join(before, node[c], source)) {
            conflict = {before, node[c], row, column};
            return false;
          }
        }
      }
      source_[row * columns_ + column] = uint16_t(source);
      wet_[row * columns_ + column] = source != 0;
    }
  }
  return true;
}

/* Along the rows first and then along the columns, which gives the cells round a cell in all eight directions. */
bool BodyCells::add_ring(CellConflict &conflict)
{
  const auto widen = [&](int stride, bool rows) {
    const Vector<uint16_t> old = source_;
    for (int row = 0; row < rows_; row++) {
      for (int column = 0; column < columns_; column++) {
        const int at = row * columns_ + column;
        const bool first = rows ? row == 0 : column == 0, last = rows ? row == rows_ - 1 : column == columns_ - 1;
        int source = old[at];
        for (const int next : {first ? 0 : int(old[at - stride]), last ? 0 : int(old[at + stride])}) {
          const int before = source;
          if (!join(before, next, source)) {
            conflict = {before, next, row, column};
            return false;
          }
        }
        source_[at] = uint16_t(source);
      }
    }
    return true;
  };
  return widen(1, false) && widen(columns_, true);
}

/* Each round looks at the cells that the one before has left, so the result doesn't depend on a direction. Only the
 * corners of new cells can need another round. */
bool BodyCells::fill_corners(CellConflict &conflict)
{
  /* a corner by the cell south-west of it */
  const auto is_pinched = [&](int at) {
    const bool sw = source_[at], se = source_[at + 1], nw = source_[at + columns_], ne = source_[at + columns_ + 1];
    return sw == ne && se == nw && sw != se;
  };
  Vector<int> open;
  for (int row = 0; row + 1 < rows_; row++) {
    for (int column = 0; column + 1 < columns_; column++) {
      if (is_pinched(row * columns_ + column)) {
        open.append(row * columns_ + column);
      }
    }
  }
  while (open.size() > 0) {
    Vector<std::pair<int, int>> added;
    for (const int at : open) {
      const bool rising = source_[at] != 0;
      const int a = source_[rising ? at : at + 1], b = source_[rising ? at + columns_ + 1 : at + columns_];
      int source = 0;
      if (!join(a, b, source)) {
        conflict = {a, b, at / columns_, at % columns_};
        return false;
      }
      added.append({rising ? at + 1 : at, source});
      added.append({rising ? at + columns_ : at + columns_ + 1, source});
    }
    Vector<int> next;
    for (const auto &[cell, source] : added) {
      int both = 0;
      if (!join(source_[cell], source, both)) {
        conflict = {source_[cell], source, cell / columns_, cell % columns_};
        return false;
      }
      source_[cell] = uint16_t(both);
    }
    for (const auto &[cell, source] : added) {
      const int row = cell / columns_, column = cell % columns_;
      for (int r = std::max(row - 1, 0); r <= std::min(row, rows_ - 2); r++) {
        for (int c = std::max(column - 1, 0); c <= std::min(column, columns_ - 2); c++) {
          if (is_pinched(r * columns_ + c)) {
            next.append(r * columns_ + c);
          }
        }
      }
    }
    std::sort(next.begin(), next.end());
    next.resize(size_t(std::unique(next.begin(), next.end()) - next.begin()));
    open = std::move(next);
  }
  return true;
}

/* Cells whose nearest nodes are 0 or 1 gaps apart. */
bool BodyCells::find_close(CellConflict &conflict) const
{
  constexpr int kReach = 2;
  for (int row = 0; row < rows_; row++) {
    for (int column = 0; column < columns_; column++) {
      const int source = source_[row * columns_ + column];
      if (source == 0) {
        continue;
      }
      /* the cells after this one: those before it have looked here */
      for (int r = row; r <= std::min(row + kReach, rows_ - 1); r++) {
        for (int c = r == row ? column + 1 : std::max(column - kReach, 0); c <= std::min(column + kReach, columns_ - 1);
             c++)
        {
          const int other = source_[r * columns_ + c];
          if (other != 0 && water_[other] != water_[source]) {
            conflict = {source, other, row, column};
            return true;
          }
        }
      }
    }
  }
  return false;
}

bool BodyCells::make(const Water &water, int steps, CellConflict &conflict)
{
  steps_ = steps;
  rows_ = (water.rows() - 1) * steps;
  columns_ = (water.columns() - 1) * steps;
  margin_ = water.margin() * steps;
  const auto &sources = water.sources();
  joined_ = joined_waters(sources, water.marks(), water.fine_columns());
  Vector<int> order;
  for (int i = 0; i < int(sources.size()); i++) {
    order.append(i + 1);
    several_waters_ = several_waters_ || joined_.water[i] != joined_.water[0];
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) { return sources[a - 1].id < sources[b - 1].id; });
  rank_.resize(sources.size() + 1);
  water_.resize(sources.size() + 1);
  rank_[0] = 0;
  water_[0] = -1;
  for (int i = 0; i < int(order.size()); i++) {
    rank_[order[i]] = i;
    water_[i + 1] = joined_.water[i];
  }
  source_.resize(size_t(rows_) * size_t(columns_));
  wet_.resize(source_.size());
  if (!find_wet(water, conflict) || !add_ring(conflict) || !fill_corners(conflict) ||
      (several_waters_ && find_close(conflict)))
  {
    return false;
  }
  find_pieces();
  find_parts();
  return true;
}

/* ---- Pieces and parts ---- */

/* Calls @p visit for the cells beside a cell that lie in the rectangle, both ends included. */
struct CellBox {
  int row0, column0, row1, column1;
};
template <typename Visit> static void each_beside(int cell, int columns, const CellBox &box, Visit &&visit)
{
  const int row = cell / columns, column = cell % columns;
  if (row > box.row0) {
    visit(cell - columns);
  }
  if (column > box.column0) {
    visit(cell - 1);
  }
  if (column < box.column1) {
    visit(cell + 1);
  }
  if (row < box.row1) {
    visit(cell + columns);
  }
}

/* A piece without a wet cell is only the ring of a lake that ends beyond the tile or just before it. It has no water
 * that anybody could see, so it is left out. */
void BodyCells::find_pieces()
{
  piece_.resize(source_.size());
  std::fill(piece_.begin(), piece_.end(), -1);
  const CellBox tile{margin_, margin_, rows_ - 1 - margin_, columns_ - 1 - margin_};
  Vector<int> found, count;
  count.resize(rank_.size());
  std::fill(count.begin(), count.end(), 0);
  for (int row = tile.row0; row <= tile.row1; row++) {
    for (int column = tile.column0; column <= tile.column1; column++) {
      const int start = row * columns_ + column;
      if (source_[start] == 0 || piece_[start] != -1) {
        continue;
      }
      const int number = int(pieces_.size());
      int source = 0;
      bool wet = false;
      found.clear();
      found.append(start);
      piece_[start] = number;
      for (int i = 0; i < int(found.size()); i++) {
        const int at = found[i];
        join(source, source_[at], source);
        wet = wet || wet_[at];
        each_beside(at, columns_, tile, [&](int next) {
          if (source_[next] != 0 && piece_[next] == -1) {
            piece_[next] = number;
            found.append(next);
          }
        });
      }
      if (wet) {
        pieces_.append(Piece{source, count[source]++});
        continue;
      }
      for (const int at : found) {
        piece_[at] = -2;
      }
    }
  }
}

void BodyCells::find_parts()
{
  part_.resize(source_.size());
  std::fill(part_.begin(), part_.end(), -1);
  const int size = kBodyBlock * steps_, last_row = rows_ - 1 - margin_, last_column = columns_ - 1 - margin_;
  for (int south = margin_; south <= last_row; south += size) {
    for (int west = margin_; west <= last_column; west += size) {
      const CellBox block{south, west, std::min(south + size - 1, last_row), std::min(west + size - 1, last_column)};
      const int first_part = int(parts_.size());
      for (int row = block.row0; row <= block.row1; row++) {
        for (int column = block.column0; column <= block.column1; column++) {
          const int start = row * columns_ + column;
          if (piece_[start] < 0 || part_[start] >= 0) {
            continue;
          }
          Part part;
          part.block_row = (south - margin_) / size;
          part.block_column = (west - margin_) / size;
          part.piece = piece_[start];
          part.first = int(cells_.size());
          part.number_in_block = int(parts_.size()) - first_part;
          cells_.append(start);
          part_[start] = int(parts_.size());
          for (int i = part.first; i < int(cells_.size()); i++) {
            join(part.source, source_[cells_[i]], part.source);
            each_beside(cells_[i], columns_, block, [&](int next) {
              if (piece_[next] >= 0 && part_[next] < 0) {
                part_[next] = int(parts_.size());
                cells_.append(next);
              }
            });
          }
          part.count = int(cells_.size()) - part.first;
          std::sort(cells_.data() + part.first, cells_.data() + cells_.size());
          for (int i = first_part; i < int(parts_.size()); i++) {
            part.number += parts_[i].source == part.source;
          }
          parts_.append(part);
        }
      }
    }
  }
}

/* ---- The bed ---- */

/* Let L be the level of a lake, and e(n) how far the bed is below L - kBedBelow at the node n, which is at least 0. In a
 * cell the surface is the sum of w(n) (L - kBedBelow - e(n)) over 4 x 4 nodes. All w together are 1. Along one axis, the
 * two weights of the outer nodes are not above 0 and have a sum -s with 0 <= s <= 1/8, and the inner two have the sum
 * 1 + s. So the four corners of the cell have a weight of (1 + s)(1 + t), and the nodes with a weight below 0 one of
 * -(s (1 + t) + t (1 + s)). The surface can't rise above L - kBedBelow if e at each corner is at least
 *     s / (1 + s) + t / (1 + t) <= 2/9
 * of the largest e among the 16 nodes. No corner is more than 2 nodes away from one of them, so it is enough that e
 * falls by no more than one half from a node to the next, in all eight directions: that leaves 1/4.
 *
 * As a height v = L - e that means v(n) <= (L + v(m)) / 2 for neighbours. The loop lowers v until it is true. Sweeping
 * forth and back finds the end after one round, or a few where nodes of two lakes meet.
 *
 * With a river, the level is the height t(n) of the water at each node, and the body's surface goes through the same
 * nodes as the bed, with the same weights. So the depth of the bed below that surface less kBedBelow is the sum of
 * w(n) e(n) with e = t - v, and nothing above needs L to be the same at all nodes: e is at least 0 at all of them, and
 * falls by no more than one half from a node to the next. As heights: v(n) <= t(n) - (t(m) - v(m)) / 2. */
static void smooth_rim(Vector<double> &v, const Vector<double> &level, int rows, int columns, bool has_rivers)
{
  const auto lower = [&](int at, int from) {
    const double most = has_rivers ? level[at] - (level[from] - v[from]) / 2 : (level[at] + v[from]) / 2;
    if (most < v[at]) {
      v[at] = most;
      return true;
    }
    return false;
  };
  for (bool changed = true; changed;) {
    changed = false;
    for (int turn = 0; turn < 2; turn++) {
      const int ahead = turn == 0 ? 1 : -1;
      for (int i = 0; i < rows; i++) {
        const int row = turn == 0 ? i : rows - 1 - i;
        const bool has_row = turn == 0 ? row > 0 : row + 1 < rows;
        for (int k = 0; k < columns; k++) {
          const int column = turn == 0 ? k : columns - 1 - k, at = row * columns + column;
          if (level[at] == HUGE_VAL) {
            continue;
          }
          const bool has_last = turn == 0 ? column > 0 : column + 1 < columns;
          const bool has_next = turn == 0 ? column + 1 < columns : column > 0;
          const int beside = at - ahead * columns;
          const auto look = [&](bool there, int from) {
            if (there && level[from] != HUGE_VAL) {
              changed |= lower(at, from);
            }
          };
          look(has_last, at - ahead);
          look(has_row && has_last, beside - ahead);
          look(has_row, beside);
          look(has_row && has_next, beside + ahead);
        }
      }
    }
  }
}

const char *make_bed(const terrain::Terrain &terrain, const Water &water, const BodyCells &cells,
                     curves::Heightfield &bed, curves::Heightfield &surface)
{
  const int all_columns = cells.node_columns(), all_rows = cells.rows() + 1, every = kFine / cells.steps();
  /* the nodes that the surface in a cell needs: its corners, and one more all around */
  int south = all_rows, north = 0, west = all_columns, east = 0;
  for (const int cell : cells.cells()) {
    const int row = cell / cells.columns(), column = cell % cells.columns();
    south = std::min(south, std::max(row - 1, 0));
    north = std::max(north, std::min(row + 2, all_rows - 1));
    west = std::min(west, std::max(column - 1, 0));
    east = std::max(east, std::min(column + 2, all_columns - 1));
  }
  const int rows = north - south + 1, columns = east - west + 1;
  const auto nodes_of = [&](const curves::Heightfield &field) {
    Vector<double> out;
    out.reserve_exact(size_t(rows) * size_t(columns));
    const Vector<double> all = FineGround(field).heights();
    for (int row = south; row <= north; row++) {
      const double *z = all.data() + size_t(row * every) * size_t(water.fine_columns());
      for (int column = west; column <= east; column++) {
        out.append(z[column * every]);
      }
    }
    return out;
  };
  Vector<double> v = nodes_of(terrain.field()), falling, level;
  if (cells.has_rivers()) {
    falling = nodes_of(water.surface());
  }
  /* Of the nodes that two lakes need, none is at a corner of their cells. The higher level counts there: these nodes
   * have weights below 0, so what is too high only makes the bed deeper. With a river it is the lower one, so that e
   * can't be below 0 for either. */
  level.resize(v.size());
  std::fill(level.begin(), level.end(), HUGE_VAL);
  for (const BodyCells::Part &part : cells.parts()) {
    const double own = water.sources()[part.source - 1].level * terrain::kSteps;
    const bool is_level = cells.is_level(part);
    for (int i = part.first; i < part.first + part.count; i++) {
      const int row = cells.cells()[i] / cells.columns() - south, column = cells.cells()[i] % cells.columns() - west;
      for (int r = std::max(row - 1, 0); r <= std::min(row + 2, rows - 1); r++) {
        for (int c = std::max(column - 1, 0); c <= std::min(column + 2, columns - 1); c++) {
          double &there = level[r * columns + c];
          const double here = is_level ? own : falling[r * columns + c];
          there = there == HUGE_VAL ? here : cells.has_rivers() ? std::min(there, here) : std::max(there, here);
        }
      }
    }
  }
  for (int i = 0; i < int(v.size()); i++) {
    v[i] = level[i] < v[i] ? level[i] : v[i];
  }
  smooth_rim(v, level, rows, columns, cells.has_rivers());
  for (double &z : v) {
    z -= kBedBelow;
  }
  const curves::Heightfield &f = terrain.field();
  const double gap = f.h / cells.steps(), x0 = f.x0 + west * gap, y0 = f.y0 + south * gap;
  const char *error = nullptr;
  if (cells.has_rivers()) {
    error = curves::Heightfield::make(x0, y0, gap, uint32_t(columns), uint32_t(rows), std::move(falling), surface);
  }
  return error ? error :
                 curves::Heightfield::make(x0, y0, gap, uint32_t(columns), uint32_t(rows), std::move(v), bed);
}

} // namespace ubertopo::water
