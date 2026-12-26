#include "ubertopo/gen/road/fit/lane_lines.h"

#include "ubertopo/gen/terrain/terrain.h"

#include <algorithm>

namespace ubertopo::road {

using curves::Fn1D;
using curves::Poly;
using terrain::kSteps;

/* Pieces one after another, each of which begins where the one before ends. */
class Pieces {
public:
  explicit Pieces(double lo)
  {
    breaks_.append(lo);
  }
  /* A polynomial in the distance from the end of the last piece. If there is one, the first coefficient is replaced. */
  void append(double *c, int count, double to)
  {
    const double from = breaks_[breaks_.size() - 1];
    if (!(to > from)) {
      return;
    }
    if (pieces_.size() > 0) {
      c[0] = end_;
    }
    pieces_.append(Poly::exact(c, count));
    breaks_.append(to);
    end_ = pieces_[pieces_.size() - 1].eval(to - from);
  }
  Fn1D take() const
  {
    Fn1D out;
    Fn1D::make(breaks_, pieces_, out);
    return out;
  }

private:
  litestl::util::Vector<double, 2> breaks_;
  litestl::util::Vector<Poly, 1> pieces_;
  double end_ = 0;
};

Fn1D cut_to(const Fn1D &f, double lo, double hi)
{
  Pieces out(lo);
  for (int i = f.piece_at(lo); i < int(f.pieces.size()) && f.breaks[i] < hi; i++) {
    const Poly &p = f.pieces[i];
    double c[Fn1D::kMaxDegree + 1] = {0};
    const int count = std::max(int(p.c.size()), 1);
    for (int k = 0; k < int(p.c.size()); k++) {
      c[k] = p.c[k];
    }
    /* the same polynomial from lo on */
    if (const double shift = lo - f.breaks[i]; shift > 0) {
      for (int k = 0; k + 1 < count; k++) {
        for (int j = count - 2; j >= k; j--) {
          c[j] = c[j] + shift * c[j + 1];
        }
      }
    }
    out.append(c, count, std::min(f.breaks[i + 1], hi));
  }
  return out.take();
}

/* The width over [lo, hi]: 3u^2 - 2u^3 between two rows. */
static Fn1D width_of(const Lane &lane, double begin, double lo, double hi)
{
  const Vector<LaneWidth, 1> &rows = lane.widths;
  const auto at = [&](int i) { return begin + rows[i].distance * kSteps; };
  const int last = int(rows.size()) - 1;
  const double from = std::min(lo, at(0)) - kSteps;
  Pieces out(from);
  double first[1] = {rows[0].width * kSteps};
  out.append(first, 1, at(0));
  for (int i = 0; i < last; i++) {
    const double length = at(i + 1) - at(i), change = (rows[i + 1].width - rows[i].width) * kSteps;
    double c[4] = {rows[i].width * kSteps, 0, 3 * change / (length * length), -2 * change / (length * length * length)};
    out.append(c, 4, at(i + 1));
  }
  double end[1] = {rows[last].width * kSteps};
  out.append(end, 1, std::max(hi, at(last)) + kSteps);
  return cut_to(out.take(), lo, hi);
}

const char *lane_lines(const shape::RoadLine &line, const Lanes &lanes, double lo, double hi, curves::RoadBorders &out)
{
  curves::RoadSection section;
  for (int side = 0; side < kSides; side++) {
    for (const Lane &lane : lanes.side[side]) {
      (side == kLeft ? section.left : section.right)
          .append({width_of(lane, line.begin, lo, hi), Fn1D::constant(lane.crossfall, lo, hi)});
    }
  }
  return curves::road_borders(cut_to(line.heights, lo, hi), section, out);
}

} // namespace ubertopo::road
