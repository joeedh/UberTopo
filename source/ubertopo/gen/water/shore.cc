/* Where water meets the ground. */

#include "ubertopo/gen/water/shore.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using shape::LevelLine;
using terrain::kSteps;

static curves::Heightfield over_water(const terrain::Terrain &terrain, const Water &water, bool has_rivers)
{
  curves::Heightfield out = terrain.field();
  if (has_rivers) {
    Vector<double> heights;
    heights.reserve_exact(out.z.size());
    for (int i = 0; i < int(out.z.size()); i++) {
      heights.append(out.z[i] - water.surface().z[i]);
    }
    const curves::Heightfield &f = terrain.field();
    /* its sizes are those of the terrain, so nothing can be wrong with it */
    curves::Heightfield::make(f.x0, f.y0, f.h, f.nx, f.ny, std::move(heights), out);
  }
  return out;
}

Shore::Shore(const terrain::Terrain &terrain, const Water &water)
    : terrain_(&terrain), water_(&water),
      joined_(joined_waters(water.sources(), water.marks(), water.fine_columns())), ground_(terrain.field()),
      over_water_field_(over_water(terrain, water, joined_.has_rivers)), over_water_(over_water_field_), rows_(water.fine_rows() - 1),
      columns_(water.fine_columns() - 1)
{
  for (const WaterSource &source : water.sources()) {
    levels_.append(source.level * kSteps);
  }
  find_cells();
  if (!too_long_) {
    spread();
  }
}

/* ---- The cells at the shore ---- */

int Shore::source_near(int row, int column) const
{
  for (int r = std::max(row - 1, 0); r <= std::min(row + 2, rows_); r++) {
    for (int c = std::max(column - 1, 0); c <= std::min(column + 2, columns_); c++) {
      if (const int mark = water_->node(r, c)) {
        return mark;
      }
    }
  }
  return 0;
}

void Shore::find_cells()
{
  const Vector<double> heights = ground_.heights();
  const Vector<double> over = joined_.has_rivers ? over_water_.heights() : Vector<double>();
  const int nodes = columns_ + 1;
  const uint16_t *marks = water_->marks().data();
  /* whether one of four nodes in a row is wet: those of a cell and one more on each side */
  Vector<uint8_t> wide;
  wide.reserve_exact(size_t(rows_ + 1) * size_t(columns_));
  for (int row = 0; row <= rows_; row++) {
    const uint16_t *m = marks + size_t(row) * size_t(nodes);
    for (int c = 0; c < columns_; c++) {
      wide.append(uint8_t(((c > 0 ? m[c - 1] : 0) | m[c] | m[c + 1] | (c + 2 < nodes ? m[c + 2] : 0)) != 0));
    }
  }
  for (int row = 0; row < rows_; row++) {
    row_starts_.append(int(cells_.size()));
    double bend = 0, over_bend = 0;
    for (int c = 0; c < columns_; c++) {
      if (c % kFine == 0) {
        bend = ground_.most_bend(row / kFine, c / kFine) + 2 * kWetBelow;
        over_bend = joined_.has_rivers ? over_water_.most_bend(row / kFine, c / kFine) + 2 * kWetBelow : 0;
      }
      bool near = false;
      for (int r = std::max(row - 1, 0); r <= std::min(row + 2, rows_); r++) {
        near = near || wide[r * columns_ + c];
      }
      if (!near) {
        continue;
      }
      const int source = source_near(row, c);
      const double *z = (is_level(source) ? heights : over).data() + size_t(row) * size_t(nodes) + c;
      const double most_bend = is_level(source) ? bend : over_bend;
      const double lowest = std::min({z[0], z[1], z[nodes], z[nodes + 1]});
      const double highest = std::max({z[0], z[1], z[nodes], z[nodes + 1]});
      if (lowest - most_bend >= level(source) || highest + most_bend < level(source)) {
        continue;
      }
      if (int(cells_.size()) == kMostShoreCells) {
        too_long_ = true;
        return;
      }
      Cell cell;
      cell.cell = row * columns_ + c;
      cell.source = source;
      cells_.append(cell);
    }
  }
  row_starts_.append(int(cells_.size()));
}

int Shore::find(int row, int column) const
{
  if (row < 0 || column < 0 || row >= rows_ || column >= columns_) {
    return -1;
  }
  const int number = row * columns_ + column;
  const Cell *first = cells_.data() + row_starts_[row], *last = cells_.data() + row_starts_[row + 1];
  const Cell *found = std::lower_bound(first, last, number, [](const Cell &a, int b) { return a.cell < b; });
  return found != last && found->cell == number ? int(found - cells_.data()) : -1;
}

/* From the wet nodes of the fine grid the water goes from corner to corner of the parts, one step at a time. Corners
 * below the level that the lakes don't have start as `other` at the same time, so that a hollow beside the lake keeps
 * its own side of a narrow channel. A corner that has two ways of the same length goes to the one that began first, in
 * the order of the cells. */
void Shore::spread()
{
  constexpr uint16_t kOpen = 0xfffe;
  static_assert(kMostSources < kOpen);
  struct Step {
    int cell;
    int corner;
  };
  Vector<Step> queue;
  /* Marks a corner in each of the cells that have it. */
  const auto claim = [&](int cell, int corner, uint16_t mark) {
    if (cells_[cell].corners[corner] != kOpen) {
      return;
    }
    const int row = cells_[cell].cell / columns_, column = cells_[cell].cell % columns_;
    const int j = corner / kSide, i = corner % kSide;
    const int down = j == 0 ? -1 : j == kParts ? 1 : 0, left = i == 0 ? -1 : i == kParts ? 1 : 0;
    for (int dr = 0; dr <= (down != 0); dr++) {
      for (int dc = 0; dc <= (left != 0); dc++) {
        const int at = dr + dc == 0 ? cell : find(row + dr * down, column + dc * left);
        if (at >= 0) {
          const int there = (dr ? kParts - j : j) * kSide + (dc ? kParts - i : i);
          cells_[at].corners[there] = mark;
          queue.append(Step{at, there});
        }
      }
    }
  };
  for (Cell &cell : cells_) {
    double heights[kSide][kSide];
    ground(cell.source).parts(cell.cell / columns_, cell.cell % columns_, heights);
    for (int corner = 0; corner < kSide * kSide; corner++) {
      cell.corners[corner] =
          heights[corner / kSide][corner % kSide] < level(cell.source) - kWetBelow ? kOpen : kDry;
    }
  }
  for (int cell = 0; cell < int(cells_.size()); cell++) {
    const int row = cells_[cell].cell / columns_, column = cells_[cell].cell % columns_;
    for (int i = 0; i < 4; i++) {
      const int mark = water_->node(row + i / 2, column + i % 2);
      claim(cell, i / 2 * kParts * kSide + i % 2 * kParts, mark ? uint16_t(mark) : kOther);
    }
  }
  for (int at = 0; at < int(queue.size()); at++) {
    const Step step = queue[at];
    const uint16_t mark = cells_[step.cell].corners[step.corner];
    const int j = step.corner / kSide, i = step.corner % kSide;
    if (j > 0) {
      claim(step.cell, step.corner - kSide, mark);
    }
    if (i > 0) {
      claim(step.cell, step.corner - 1, mark);
    }
    if (i < kParts) {
      claim(step.cell, step.corner + 1, mark);
    }
    if (j < kParts) {
      claim(step.cell, step.corner + kSide, mark);
    }
  }
  for (Cell &cell : cells_) {
    for (uint16_t &corner : cell.corners) {
      corner = corner == kOpen ? kOther : corner;
    }
  }
}

/* ---- The parts of a cell ---- */

/* A corner of the water in a part. x and y go from 0 to 1, and the depth is in steps. */
struct Corner {
  double x, y, depth;
};
/* A piece of the water in a part, to the left of its sides. */
struct Piece {
  int count = 0;
  Corner corners[6];
  /* the shore goes from corners[shore] to the next one; -1 without a shore */
  int shore = -1;
  int source = 0;
};
struct Shore::Part {
  int count = 0;
  Piece pieces[2];
};

static bool is_wet(uint16_t corner)
{
  return corner != 0 && corner != 0xffff;
}

Shore::Part Shore::part(const Cell &cell, const double heights[kSide][kSide], int row, int column) const
{
  /* counterclockwise from the south-west */
  constexpr int kX[4] = {0, 1, 1, 0}, kY[4] = {0, 0, 1, 1};
  uint16_t marks[4];
  double depths[4];
  int wet = 0;
  for (int i = 0; i < 4; i++) {
    marks[i] = cell.corners[(row + kY[i]) * kSide + column + kX[i]];
    depths[i] = level(cell.source) - heights[row + kY[i]][column + kX[i]];
    wet += is_wet(marks[i]);
  }
  Part out;
  if (wet == 0) {
    return out;
  }
  const auto add_corner = [&](Piece &piece, int i) {
    piece.corners[piece.count++] = Corner{double(kX[i]), double(kY[i]), depths[i]};
    piece.source = piece.source ? piece.source : marks[i];
  };
  if (wet == 4) {
    out.count = 1;
    for (int i = 0; i < 4; i++) {
      add_corner(out.pieces[0], i);
    }
    return out;
  }
  /* Where the shore crosses the side between a wet and another corner. Beside water that the lake doesn't reach, it is
   * in the middle. */
  const auto add_crossing = [&](Piece &piece, int from, int to) {
    const bool other = marks[to] == kOther;
    const double t = other ? 0.5 : depths[from] / (depths[from] - std::min(depths[to], 0.0));
    piece.corners[piece.count++] = Corner{kX[from] + t * (kX[to] - kX[from]), kY[from] + t * (kY[to] - kY[from]),
                                          other ? (depths[from] + depths[to]) / 2 : 0.0};
  };
  /* each run of wet corners is a piece of its own, also two opposite corners */
  for (int first = 0; first < 4; first++) {
    if (!is_wet(marks[first]) || is_wet(marks[(first + 3) % 4])) {
      continue;
    }
    Piece &piece = out.pieces[out.count++];
    add_crossing(piece, first, (first + 3) % 4);
    int i = first;
    for (; is_wet(marks[i]); i = (i + 1) % 4) {
      add_corner(piece, i);
    }
    add_crossing(piece, (i + 3) % 4, i);
    piece.shore = piece.count - 1; /* back to the first one */
  }
  return out;
}

void Shore::lines(Vector<LevelLine> &out) const
{
  const curves::Heightfield &field = terrain_->field();
  const double part_size = field.h / (kFine * kParts);
  for (const Cell &cell : cells_) {
    double heights[kSide][kSide];
    ground(cell.source).parts(cell.cell / columns_, cell.cell % columns_, heights);
    const int first_row = cell.cell / columns_ * kParts, first_column = cell.cell % columns_ * kParts;
    for (int row = 0; row < kParts; row++) {
      for (int column = 0; column < kParts; column++) {
        const Part part = this->part(cell, heights, row, column);
        const auto place = [&](const Corner &corner) {
          return shape::LevelPoint{(field.x0 + (first_column + column + corner.x) * part_size) / kSteps,
                                   (field.y0 + (first_row + row + corner.y) * part_size) / kSteps};
        };
        for (int i = 0; i < part.count; i++) {
          const Piece &piece = part.pieces[i];
          if (piece.shore >= 0) {
            out.append(LevelLine{place(piece.corners[piece.shore]), place(piece.corners[0])});
          }
        }
      }
    }
  }
}

/* ---- Questions about places ---- */

/* The number of the gap that a place is in, and how far into it from 0 to 1. */
static int gap_at(double place, double first, double gap, int count, double &into)
{
  const double at = (place - first) / gap;
  const int out = std::clamp(int(std::floor(at)), 0, count - 1);
  into = std::clamp(at - out, 0.0, 1.0);
  return out;
}

WaterPlace Shore::at(double x, double y) const
{
  const curves::Heightfield &field = terrain_->field();
  double u = 0, v = 0;
  const int column = gap_at(x, field.x0, field.h / kFine, columns_, u);
  const int row = gap_at(y, field.y0, field.h / kFine, rows_, v);
  WaterPlace out;
  const int near = source_near(row, column);
  if (near == 0) {
    out.surface = curves::HeightfieldView(&water_->surface()).height(x, y) / kSteps;
    return out;
  }
  out.surface = is_level(near) ? water_->sources()[near - 1].level :
                                 curves::HeightfieldView(&water_->surface()).height(x, y) / kSteps;
  const double depth = level(near) - curves::HeightfieldView(&this->field(near)).height(x, y);
  const int found = find(row, column);
  if (found < 0) {
    out.source = water_->cell(row, column);
  }
  else {
    double a = 0, b = 0;
    const int i = gap_at(u * kParts, 0, 1, kParts, a), j = gap_at(v * kParts, 0, 1, kParts, b);
    const uint16_t *corners = cells_[found].corners;
    int wet = 0;
    /* the nearest corner that is below the level says which water this is */
    double least = 4;
    uint16_t nearest = kDry;
    for (int k = 0; k < 4; k++) {
      const int kx = k % 2, ky = k / 2;
      const uint16_t mark = corners[(j + ky) * kSide + i + kx];
      wet += is_wet(mark);
      const double square = (a - kx) * (a - kx) + (b - ky) * (b - ky);
      if (mark != kDry && square < least) {
        least = square;
        nearest = mark;
      }
    }
    out.source = is_wet(nearest) && (wet == 4 || depth > kWetBelow) ? nearest : 0;
  }
  out.depth = out.source ? std::max(depth, 0.0) / kSteps : 0.0;
  return out;
}

/* ---- Sizes ---- */

template <typename Visit> void Shore::each_lowest_node(Visit &&visit) const
{
  const Vector<double> level_ground = ground_.heights();
  const Vector<double> over = joined_.has_rivers ? over_water_.heights() : Vector<double>();
  const int margin = terrain_->margin() * kFine, nodes = columns_ + 1;
  for (int row = margin; row <= rows_ - margin; row++) {
    for (int column = margin; column <= columns_ - margin; column++) {
      const int node = row * nodes + column, source = water_->node(row, column);
      const Vector<double> &heights = source && !is_level(source) ? over : level_ground;
      bool lowest = source != 0;
      for (int r = std::max(row - 1, margin); lowest && r <= std::min(row + 1, rows_ - margin); r++) {
        for (int c = std::max(column - 1, margin); lowest && c <= std::min(column + 1, columns_ - margin); c++) {
          /* on level ground the first node counts for all */
          const int other = r * nodes + c;
          lowest = water_->node(r, c) != source ||
                   (other < node ? heights[node] < heights[other] : heights[node] <= heights[other]);
        }
      }
      if (lowest) {
        visit(source, row, column);
      }
    }
  }
}

Shore::Deepest Shore::go_down(int source, double x, double y) const
{
  const curves::Heightfield &field = terrain_->field();
  const curves::HeightfieldView ground(&this->field(source));
  const double gap = field.h / kFine;
  const double most_x = -field.x0 - terrain_->margin() * field.h, most_y = -field.y0 - terrain_->margin() * field.h;
  Deepest best{level(source) - ground.height(x, y), x, y};
  for (double step = gap / 2; step >= gap / 512; step /= 2) {
    for (int moves = 0, moved = 1; moved && moves < 4; moves++) {
      moved = 0;
      const Deepest from = best;
      for (int k = 0; k < 9; k++) {
        const double u = std::clamp(from.x + (k % 3 - 1) * step, -most_x, most_x);
        const double v = std::clamp(from.y + (k / 3 - 1) * step, -most_y, most_y);
        const double depth = level(source) - ground.height(u, v);
        if (depth > best.depth && at(u, v).source == source) {
          best = Deepest{depth, u, v};
          moved = 1;
        }
      }
    }
  }
  return best;
}

Vector<LakeSize> Shore::sizes() const
{
  const curves::Heightfield &field = terrain_->field();
  const int margin = terrain_->margin() * kFine;
  const double gap = field.h / kFine, part_size = gap / kParts;
  Vector<LakeSize> out;
  Vector<Deepest> deepest;
  out.resize(levels_.size());
  deepest.resize(levels_.size());
  const auto look = [&](int source, double depth, double x, double y) {
    if (depth > deepest[source - 1].depth) {
      deepest[source - 1] = Deepest{depth, x, y};
    }
  };
  for (int row = margin; row < rows_ - margin; row++) {
    for (int column = margin; column < columns_ - margin; column++) {
      const double x = field.x0 + column * gap, y = field.y0 + row * gap;
      const int found = find(row, column);
      if (found < 0) {
        if (const int source = water_->cell(row, column)) {
          out[source - 1].area += gap * gap;
          out[source - 1].volume += gap * gap * (level(source) - ground(source).mean(row, column));
        }
        continue;
      }
      const Cell &cell = cells_[found];
      double heights[kSide][kSide];
      ground(cell.source).parts(row, column, heights);
      for (int j = 0; j < kParts; j++) {
        for (int i = 0; i < kParts; i++) {
          const Part part = this->part(cell, heights, j, i);
          for (int k = 0; k < part.count; k++) {
            const Piece &piece = part.pieces[k];
            LakeSize &size = out[piece.source - 1];
            const Corner &a = piece.corners[0];
            for (int n = 0; n < piece.count; n++) {
              const Corner &c = piece.corners[n];
              look(piece.source, c.depth, x + (i + c.x) * part_size, y + (j + c.y) * part_size);
            }
            for (int n = 1; n + 1 < piece.count; n++) {
              const Corner &b = piece.corners[n], &c = piece.corners[n + 1];
              const double area = ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) / 2 * part_size * part_size;
              size.area += area;
              size.volume += area * (a.depth + b.depth + c.depth) / 3;
            }
          }
        }
      }
    }
  }
  each_lowest_node([&](int source, int row, int column) {
    const Deepest found = go_down(source, field.x0 + column * gap, field.y0 + row * gap);
    look(source, found.depth, found.x, found.y);
  });
  for (int i = 0; i < int(out.size()); i++) {
    out[i].area /= kSteps * kSteps;
    out[i].volume /= kSteps * kSteps * kSteps;
    out[i].deepest = deepest[i].depth / kSteps;
  }
  return out;
}

} // namespace ubertopo::water
