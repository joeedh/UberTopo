#include "ubertopo/gen/road/fit/near_itself.h"

#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/deviation.h"

#include <algorithm>

namespace ubertopo::road {

using terrain::kSteps;

/* The least distance of a foot from the edge of the tile, and of two places of the outline. */
constexpr double kLeastGap = kSteps;
/* Along the foot: this close to a crossing it may be near the edge, and places this close may be near each other. */
constexpr double kNearAlong = 10 * kSteps;
/* The two feet are beside each other. Only places so far apart along the road are a fault. */
constexpr double kNearOpposite = 30 * kSteps;
constexpr double kFlatness = 0.05 * kSteps;
constexpr double kPiece = 5 * kSteps, kCell = 8 * kSteps;

struct Piece {
  Place a, b;
  int side = 0;
  /* along the foot to `a`, and along the road to the middle */
  double along = 0, at = 0;
};

static double to_segment(Place p, Place a, Place b)
{
  const double x = b.x - a.x, y = b.y - a.y, square = x * x + y * y;
  const double t = square > 0 ? std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / square, 0.0, 1.0) : 0;
  return distance_of(p, {a.x + t * x, a.y + t * y});
}

static double turn(Place a, Place b, Place c)
{
  return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static double gap_between(const Piece &p, const Piece &q)
{
  if (turn(p.a, p.b, q.a) * turn(p.a, p.b, q.b) < 0 && turn(q.a, q.b, p.a) * turn(q.a, q.b, p.b) < 0) {
    return 0;
  }
  return std::min({to_segment(p.a, q.a, q.b), to_segment(p.b, q.a, q.b), to_segment(q.a, p.a, p.b),
                   to_segment(q.b, p.a, p.b)});
}

/* Adds the pieces of a foot, and gives its length, or -1. */
static double add_pieces(const Border &foot, int side, curves::Curve3 *curve, Vector<Piece> &out)
{
  const curves::XYOfCurve line(curve);
  litestl::util::Vector<double> places;
  if (!curves::flatten<2>(line, foot.enter, foot.leave, kFlatness, places)) {
    return -1;
  }
  const auto place = [&](double s) {
    curves::Vec<2> q;
    line.eval(s, 0, &q, curves::Side::Above);
    return Place{q[0], q[1]};
  };
  double along = 0;
  Place a = place(places[0]);
  for (int i = 1; i < int(places.size()); i++) {
    const Place b = place(places[i]);
    const int count = std::max(int(std::ceil(distance_of(a, b) / kPiece)), 1);
    Place from = a;
    for (int j = 1; j <= count; j++) {
      const double part = double(j) / count;
      const Place to = {a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part};
      const double at = places[i - 1] + (places[i] - places[i - 1]) * (j - 0.5) / count;
      out.append({from, to, side, along, at});
      along += distance_of(from, to);
      from = to;
    }
    a = b;
  }
  return along;
}

/* The pieces by the square of the plane that they begin in. */
class Cells {
public:
  explicit Cells(const Vector<Piece> &pieces)
  {
    for (int i = 0; i < int(pieces.size()); i++) {
      entries_.append({number(pieces[i].a.x), number(pieces[i].a.y), i});
    }
    std::sort(entries_.begin(), entries_.end(), before);
  }
  static int number(double v)
  {
    return int(std::floor(v / kCell));
  }
  /* Calls f(index) for the pieces of a square, in their order. */
  template <typename F> void each(int x, int y, F &&f) const
  {
    const Entry *const end = entries_.data() + entries_.size();
    for (const Entry *e = std::lower_bound(entries_.data(), end, Entry{x, y, -1}, before);
         e != end && e->x == x && e->y == y; e++)
    {
      f(e->index);
    }
  }

private:
  struct Entry {
    int x, y, index;
  };
  static bool before(const Entry &a, const Entry &b)
  {
    return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.index < b.index;
  }
  Vector<Entry> entries_;
};

Closeness check_closeness(const Corridor &c,
                          const CorridorCurves &curves,
                          const curves::attr::PoolStore &store,
                          const TileEdge &tile)
{
  Vector<Piece> pieces;
  for (const int side : {kRight, kLeft}) {
    const int first = int(pieces.size());
    const int foot = c.foot(side);
    curves::Curve3 *const line = curves::curve3(store, curves.borders[foot]).release();
    const double length = add_pieces(c.borders[foot], side, line, pieces);
    if (length < 0) {
      return {Closeness::Fault::NoOutline, side, 0, 0};
    }
    for (int i = first; i < int(pieces.size()); i++) {
      const Piece &p = pieces[i];
      if (p.along > kNearAlong && p.along < length - kNearAlong &&
          std::min(tile.depth(p.a), tile.depth(p.b)) < kLeastGap)
      {
        return {Closeness::Fault::RunsAlongEdge, side, p.at, p.at};
      }
    }
  }
  const Cells cells(pieces);
  for (int i = 0; i < int(pieces.size()); i++) {
    const Piece &p = pieces[i];
    /* the first piece behind this one that is too close */
    int found = -1;
    for (int x = -2; x <= 2; x++) {
      for (int y = -2; y <= 2; y++) {
        cells.each(Cells::number(p.a.x) + x, Cells::number(p.a.y) + y, [&](int j) {
          const Piece &q = pieces[j];
          const bool is_apart = p.side == q.side ? q.along - p.along > kNearAlong :
                                                   std::fabs(p.at - q.at) > kNearOpposite;
          if (j > i && (found < 0 || j < found) && is_apart && gap_between(p, q) < kLeastGap) {
            found = j;
          }
        });
      }
    }
    if (found >= 0) {
      return {Closeness::Fault::NearItself, p.side, std::min(p.at, pieces[found].at), std::max(p.at, pieces[found].at)};
    }
  }
  return {};
}

} // namespace ubertopo::road
