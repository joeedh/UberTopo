/* The nearest place on the line of a river. */

#include "ubertopo/gen/water/river_line.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using terrain::kSteps;

/* A bend is taken as straight pieces of at most this many metres, as terrain.level_along does. */
constexpr double kPiece = 0.5;

double RiverLine::square_to(const Piece &piece, double x, double y, double &on)
{
  const double dx = x - piece.x, dy = y - piece.y;
  on = std::clamp(dx * piece.ux + dy * piece.uy, 0.0, piece.length);
  const double ox = dx - on * piece.ux, oy = dy - on * piece.uy;
  return ox * ox + oy * oy;
}

template <typename Visit> void RiverLine::each_cell(const Piece &piece, double most, Visit &&visit) const
{
  const double x1 = piece.x + piece.length * piece.ux, y1 = piece.y + piece.length * piece.uy;
  /* as numbers from -1 to the count, so that a line far away can't leave the range of an int */
  const auto cell_at = [&](double place, double origin, int count) {
    return int(std::floor(std::clamp((place - origin) / gap_, -1.0, double(count))));
  };
  const int row0 = std::max(cell_at(std::min(piece.y, y1) - most, y0_, rows_), 0);
  const int row1 = std::min(cell_at(std::max(piece.y, y1) + most, y0_, rows_), rows_ - 1);
  const int column0 = std::max(cell_at(std::min(piece.x, x1) - most, x0_, columns_), 0);
  const int column1 = std::min(cell_at(std::max(piece.x, x1) + most, x0_, columns_), columns_ - 1);
  for (int row = row0; row <= row1; row++) {
    for (int column = column0; column <= column1; column++) {
      double on = 0;
      const double square = square_to(piece, x0_ + (column + 0.5) * gap_, y0_ + (row + 0.5) * gap_, on);
      if (square <= most * most) {
        visit(row * columns_ + column, square);
      }
    }
  }
}

RiverLine::RiverLine(const terrain::Terrain &terrain, const shape::Measured &along, double farthest)
    : along_(along), x0_(terrain.field().x0 / kSteps), y0_(terrain.field().y0 / kSteps),
      gap_(terrain.field().h / kSteps), farthest_(farthest), rows_(terrain.rows() - 1), columns_(terrain.columns() - 1)
{
  for (int run = 0; run < along.runs(); run++) {
    const int count = along.curve(run) ? int(std::ceil(along.length(run) / kPiece)) : 1;
    proc::Frame a = along.on_run(run, 0);
    for (int i = 1; i <= count; i++) {
      const proc::Frame b = along.on_run(run, i == count ? 1 : double(i) / count);
      const double x = b.at[0] - a.at[0], y = b.at[1] - a.at[1], length = std::sqrt(x * x + y * y);
      if (length > 0) {
        pieces_.append(Piece{run, double(i - 1) / count, i == count ? 1 : double(i) / count, a.at[0], a.at[1],
                             x / length, y / length, length});
        a = b;
      }
    }
  }
  /* The middle of a cell is up to half a diagonal from its places. So the nearest piece of a place is at most a whole
   * diagonal farther from the middle than the piece that is nearest to the middle. */
  const double diagonal = gap_ * 1.4143, most = farthest + diagonal;
  Vector<double> least;
  least.resize(size_t(rows_) * size_t(columns_));
  std::fill(least.begin(), least.end(), HUGE_VAL);
  for (const Piece &piece : pieces_) {
    each_cell(piece, most, [&](int cell, double square) { least[cell] = std::min(least[cell], square); });
  }
  struct Near {
    int cell, piece;
  };
  Vector<Near> found;
  starts_.resize(least.size() + 1);
  std::fill(starts_.begin(), starts_.end(), 0);
  for (int i = 0; i < int(pieces_.size()); i++) {
    each_cell(pieces_[i], most, [&](int cell, double square) {
      const double limit = std::sqrt(least[cell]) + diagonal;
      if (square <= limit * limit) {
        found.append(Near{cell, i});
        starts_[cell + 1]++;
      }
    });
  }
  for (int cell = 0; cell < int(least.size()); cell++) {
    starts_[cell + 1] += starts_[cell];
  }
  near_.resize(found.size());
  Vector<int> next = starts_;
  for (const Near &near : found) {
    near_[next[near.cell]++] = near.piece;
  }
}

RiverPlace RiverLine::nearest(double x, double y) const
{
  const int row = int(std::clamp(std::floor((y - y0_) / gap_), 0.0, double(rows_ - 1)));
  const int column = int(std::clamp(std::floor((x - x0_) / gap_), 0.0, double(columns_ - 1)));
  const int cell = row * columns_ + column;
  RiverPlace out;
  double best_on = 0;
  int best = -1;
  for (int i = starts_[cell]; i < starts_[cell + 1]; i++) {
    double on = 0;
    const double square = square_to(pieces_[near_[i]], x, y, on);
    if (square < out.square) {
      out.square = square;
      best = near_[i];
      best_on = on;
    }
  }
  if (best < 0 || out.square > farthest_ * farthest_) {
    return RiverPlace();
  }
  const Piece &piece = pieces_[best];
  const double part = piece.from + best_on / piece.length * (piece.to - piece.from);
  out.along = along_.start(piece.run) + along_.length(piece.run) * part;
  out.height = along_.on_run(piece.run, part).at[2];
  out.left = piece.ux * (y - piece.y) - piece.uy * (x - piece.x) > 0;
  return out;
}

} // namespace ubertopo::water
