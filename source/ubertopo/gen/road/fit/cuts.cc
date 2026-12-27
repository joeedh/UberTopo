#include "ubertopo/gen/road/fit/cuts.h"

#include "ubertopo/curves/deviation.h"
#include "ubertopo/gen/road/daylight_build.h"
#include "ubertopo/gen/road/fit/crossings.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/proc/text/text.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::road {

using curves::Vec;
using terrain::kSteps;

/* How long the pieces are at first, and how many there can be between two corners. */
constexpr double kFirstPiece = 8 * kSteps;
constexpr int kMostPieces = 256;

/* One strip at one end of the road. */
class Cutter {
public:
  Cutter(const curves::SurfaceEval &surface, int piece, const RoadFrame &frame, const TileEdge &tile)
      : surface_(surface), piece_(piece), frame_(frame), tile_(tile)
  {
  }

  /* The point at a place on the outline. @p s is where the search for it begins. */
  bool point(Place p, double s, CutPoint &out) const
  {
    double t = 0;
    if (!frame_.locate(p, s, t)) {
      return false;
    }
    Vec<3> q;
    surface_.eval_piece(s, t, 0, &q, piece_);
    out = {p.x, p.y, std::round(q[2]) + 0.0, s + 0.0, t + 0.0};
    return true;
  }

  /* Adds what is between two points on the same side of the tile, and the second one. */
  bool line(const CutPoint &a, const CutPoint &b, Cut &out) const
  {
    const double length = distance_of({a.x, a.y}, {b.x, b.y});
    for (int count = std::max(int(length / kFirstPiece), 1); count <= kMostPieces; count *= 2) {
      Vector<CutPoint> points;
      for (int i = 1; i < count; i++) {
        const double part = double(i) / count;
        CutPoint p;
        const Place at = tile_.on_grid({a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part});
        if (!point(at, a.s + (b.s - a.s) * part, p)) {
          return false;
        }
        points.append(p);
      }
      points.append(b);
      Vector<double> tolerances;
      CutPoint from = a;
      for (const CutPoint &to : points) {
        double tolerance = 0;
        if (!deviation(from, to, tolerance)) {
          break;
        }
        tolerances.append(tolerance);
        from = to;
      }
      if (tolerances.size() == points.size()) {
        for (int i = 0; i < count; i++) {
          out.points.append(points[i]);
          out.tolerances.append(tolerances[i]);
        }
        return true;
      }
    }
    return false;
  }

private:
  bool deviation(const CutPoint &a, const CutPoint &b, double &out) const
  {
    if (a.x == b.x && a.y == b.y) {
      return false;
    }
    curves::PcurveGeom line;
    line.chord = std::make_unique<curves::Segment2>();
    if (curves::Segment2::make(a.s, a.t, b.s, b.t, *line.chord)) {
      return false;
    }
    line.segment = line.chord.get();
    line.eval = line.chord->evaluator();
    line.pe = line.eval->eval_error();
    curves::DeviationEdge edge;
    edge.p0 = Vec<3>(a.x, a.y, a.z);
    edge.p1 = Vec<3>(b.x, b.y, b.z);
    /* a look at three places is much cheaper than a proof that fails */
    for (const double part : {0.25, 0.5, 0.75}) {
      Vec<3> q;
      surface_.eval_piece(a.s + (b.s - a.s) * part, a.t + (b.t - a.t) * part, 0, &q, piece_);
      if (std::fabs(q[2] - (a.z + (b.z - a.z) * part)) > kMostTolerance) {
        return false;
      }
    }
    const double most = curves::deviation_bound(edge, line, surface_, piece_, 0, 1, kMostTolerance);
    if (!std::isfinite(most)) {
      return false;
    }
    out = std::min(curves::daylight_detail::pow2_up(most), kMostTolerance);
    return true;
  }

  const curves::SurfaceEval &surface_;
  int piece_ = 0;
  const RoadFrame &frame_;
  const TileEdge &tile_;
};

/* The point where a border crosses the edge. */
static CutPoint border_point(const Border &border, int end, const RoadFrame &frame, const TileEdge &tile)
{
  const double s = end == 0 ? border.enter : border.leave, t = border.offset.eval(s);
  const Place p = tile.on_grid(frame.place(s, t));
  return {p.x, p.y, std::round(border.height.eval(s)) + 0.0, s, t};
}

/* The cut through one strip at one end. */
static bool make_cut(const Corridor &c, const curves::SurfaceEval &surface, int strip, int end, const RoadFrame &frame,
                     const TileEdge &tile, Cut &out, string &why)
{
  const Cutter cutter(surface, CorridorCurves::piece(c, strip), frame, tile);
  const CutPoint a = border_point(c.borders[strip], end, frame, tile);
  const CutPoint b = border_point(c.borders[strip + 1], end, frame, tile);
  const auto refuse = [&]() {
    why = "the road can't be cut exactly enough where it ";
    proc::append(why, end == 0 ? "enters" : "leaves");
    proc::append(why, " the tile, at the distance ");
    terrain::append_metres(why, c.distance(a.s));
    return false;
  };
  /* seen from above the tile's outline goes from the right to the left where the road leaves it */
  const Place from = {a.x, a.y}, to = {b.x, b.y};
  const Vector<Place> corners = end == 0 ? corners_between(tile, to, from) : corners_between(tile, from, to);
  if (corners.size() > 1) {
    return refuse();
  }
  out.points.append(a);
  CutPoint last = a;
  for (const Place &corner : corners) {
    CutPoint p;
    if (!cutter.point(corner, a.s, p) || !cutter.line(a, p, out)) {
      return refuse();
    }
    last = p;
  }
  return cutter.line(last, b, out) || refuse();
}

bool make_cuts(Corridor &c, const CorridorCurves &curves, const curves::attr::PoolStore &store, const RoadFrame &frame,
               const TileEdge &tile, string &why)
{
  /* An evaluator looks at the whole road when it is made, so there is one for all lanes. That takes as long as the
   * cuts, and is done side by side as well. */
  const curves::attr::PoolRef surfaces[3] = {curves.slopes[kRight], curves.road, curves.slopes[kLeft]};
  litestl::util::UniquePtr<curves::SurfaceEval> evaluators[3];
  topo::for_each_pulled(3, [&](int i) { evaluators[i] = curves::surface(store, surfaces[i]); });
  struct Result {
    Cut cut;
    string why;
    bool is_made = false;
  };
  const int strips = c.strips();
  Vector<Result> results;
  results.resize(2 * strips);
  topo::for_each_pulled(2 * strips, [&](int i) {
    const int strip = i % strips;
    const curves::SurfaceEval &surface = *evaluators[strip == 0 ? 0 : strip + 1 == strips ? 2 : 1];
    results[i].is_made = make_cut(c, surface, strip, i / strips, frame, tile, results[i].cut, results[i].why);
  });
  for (int end = 0; end < 2; end++) {
    c.cuts[end].clear();
    for (int strip = 0; strip < strips; strip++) {
      Result &result = results[end * strips + strip];
      if (!result.is_made) {
        why = std::move(result.why);
        return false;
      }
      c.cuts[end].append(std::move(result.cut));
    }
  }
  return true;
}

} // namespace ubertopo::road
