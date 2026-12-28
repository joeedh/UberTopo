#include "ubertopo/shape/scatter/area_rows.h"

#include "ubertopo/geom/coord.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

Vector<LevelLine> sides_of(const Profile &area)
{
  Vector<LevelLine> out;
  out.reserve_exact(size_t(area.size()));
  for (int i = 0; i < area.size(); i++) {
    const int to = area.next(i);
    out.append(LevelLine{{area.x(i), area.y(i)}, {area.x(to), area.y(to)}});
  }
  return out;
}

AreaRows::AreaRows(const Vector<LevelLine> &sides, double spacing) : spacing_(spacing)
{
  sides_.reserve_exact(sides.size());
  for (const LevelLine &side : sides) {
    Side s{{side.a.x, side.a.y}, {side.b.x, side.b.y}, {}, {}};
    for (int c = 0; c < 2; c++) {
      s.low[c] = std::min(s.a[c], s.b[c]);
      s.high[c] = std::max(s.a[c], s.b[c]);
    }
    sides_.append(s);
  }
  std::stable_sort(sides_.data(), sides_.data() + sides_.size(),
                   [](const Side &a, const Side &b) { return a.low[1] < b.low[1]; });
}

void AreaRows::start_row(int64_t j)
{
  /* a point's y is such a product with a factor between these two, so no rounding takes it out of the row */
  const double low = double(j) * spacing_, high = double(j + 1) * spacing_;
  while (next_side_ < int(sides_.size()) && sides_[next_side_].low[1] <= high) {
    reaching_.append(next_side_++);
  }
  int kept = 0;
  for (const int side : reaching_) {
    if (sides_[side].high[1] >= low) {
      reaching_[kept++] = side;
    }
  }
  reaching_.resize(kept);

  row_.clear();
  near_.clear();
  next_in_row_ = 0;
  turns_ = 0;
  for (const int side : reaching_) {
    const Side &s = sides_[side];
    double left = s.low[0], right = s.high[0];
    const bool passes = s.low[1] <= low && s.high[1] > high;
    if (passes) {
      const double slope = (s.b[0] - s.a[0]) / (s.b[1] - s.a[1]);
      const double x = s.a[0] + (low - s.a[1]) * slope, y = s.a[0] + (high - s.a[1]) * slope;
      left = std::max(left, std::min(x, y));
      right = std::min(right, std::max(x, y));
    }
    /* the two are rounded, by far less than the cell that is added on both sides */
    row_.append(InRow{side, int64_t(std::floor(left / spacing_)) - 1,
                      passes ? int64_t(std::floor(right / spacing_)) + 1 : INT64_MAX});
  }
  std::stable_sort(row_.data(), row_.data() + row_.size(),
                   [](const InRow &a, const InRow &b) { return a.first < b.first; });
}

AreaRows::Cell AreaRows::start_cell(int64_t i)
{
  while (next_in_row_ < int(row_.size()) && row_[next_in_row_].first <= i) {
    near_.append(row_[next_in_row_++]);
  }
  int kept = 0;
  for (const InRow &r : near_) {
    if (r.last >= i) {
      near_[kept++] = r;
    }
    else {
      turns_ += turn_of(sides_[r.side]);
    }
  }
  near_.resize(kept);
  return kept > 0 ? Cell::Unsure : turns_ != 0 ? Cell::Inside : Cell::Outside;
}

/* Whether a level line from far on the left to the point crosses the side. A side has its lower end and not its upper
 * one, so a line through a corner crosses one of two sides that go on in the same direction. */
AreaRows::Meets AreaRows::meet(const Side &s, double x, double y)
{
  if (y < s.low[1] || y > s.high[1] || x < s.low[0]) {
    return Meets::No;
  }
  const bool up = s.a[1] <= y && s.b[1] > y, down = s.b[1] <= y && s.a[1] > y;
  if (x > s.high[0]) {
    return up || down ? Meets::Left : Meets::No;
  }
  using Traits = geom::CoordTraits<double>;
  const int turn = Traits::orient2d({s.a[0], s.a[1]}, {s.b[0], s.b[1]}, {x, y});
  if (turn == 0) {
    return Meets::On; /* it is on the line, and in the side's box */
  }
  return (up && turn < 0) || (down && turn > 0) ? Meets::Left : Meets::No;
}

bool AreaRows::has_point(double x, double y) const
{
  int turns = turns_;
  for (const InRow &r : near_) {
    const Meets how = meet(sides_[r.side], x, y);
    if (how == Meets::On) {
      return true;
    }
    turns += how == Meets::Left ? turn_of(sides_[r.side]) : 0;
  }
  return turns != 0;
}

} // namespace ubertopo::shape
