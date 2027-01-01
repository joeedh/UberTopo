#include "ubertopo/gen/road/place/road_net.h"

#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/deviation.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/topo/curve_geom.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using curves::attr::PoolRef;
using proc::view;
using shape::BodyParts;
using Point = geom::Point<geom::Lattice>;

/* The straight line between two corners stays this close to the border. */
constexpr double kMostBow = terrain::kSteps;
/* A border is looked at in so many places between two corners, and at least each 4 m. */
constexpr int kLeastLooks = 15;
constexpr double kLookGap = 4 * terrain::kSteps;
/* A piece of 10 km with the tightest bend needs 11. */
constexpr int kMostSplits = 14;
constexpr double kOutlineFlatness = 0.05 * terrain::kSteps;

/* ---- Names ---- */

/* A border is named by the lane that it is the outer edge of, so it keeps its name when others come or go. */
string RoadNet::border_key(int border, std::string_view &what) const
{
  for (int side = 0; side < kSides; side++) {
    if (border == c_.foot(side)) {
      what = "foot";
      return kSideNames[side];
    }
  }
  if (border == c_.middle) {
    what = "middle";
    return string();
  }
  what = "lane";
  /* strip i is between the borders i and i + 1, and its lane has the number i - 1 */
  return c_.lanes[border < c_.middle ? border - 1 : border - 2].key;
}

string RoadNet::border_name(int border) const
{
  std::string_view what;
  const string key = border_key(border, what);
  return proc::make_string(what) + " " + key;
}

bool RoadNet::add_vertex(const PlaceName &name, double x, double y, double z, uint32_t &out)
{
  Point p;
  if (!topo::round_point<geom::Lattice>(litestl::math::double3(x, y, z), p)) {
    return false;
  }
  out = uint32_t(parts_.vertices.size());
  parts_.vertices.append(BodyParts::Vertex{ids_.make(name), p});
  return true;
}

/* ---- At the edge of the tile ---- */

constexpr const char *kTooFar = "the road goes beyond 8192 m";

static PoolRef add_line(curves::attr::PoolStore &store, double s0, double t0, double s1, double t1)
{
  curves::Segment2 line;
  if (curves::Segment2::make(s0, t0, s1, t1, line)) {
    return PoolRef();
  }
  return curves::store_interner(store)(curves::segment2_kind(), line);
}

bool RoadNet::add_cuts(string &why)
{
  constexpr const char *kEnds[] = {"enter", "leave"};
  for (int end = 0; end < 2; end++) {
    for (int strip = 0; strip < c_.strips(); strip++) {
      const Cut &cut = c_.cuts[end][strip];
      Vector<uint32_t> corners;
      Vector<PoolRef> lines;
      const int last = int(cut.points.size()) - 1;
      for (int i = 0; i <= last; i++) {
        const CutPoint &p = cut.points[i];
        uint32_t corner = 0;
        if (i == 0 && strip > 0) {
          corner = ends_[end][strip];
        }
        else {
          std::string_view what = kEnds[end];
          string key;
          int64_t number = 0;
          if (i == 0 || i == last) {
            key = border_name(strip + (i > 0 ? 1 : 0));
          }
          else {
            what = end == 0 ? "cut_enter" : "cut_leave";
            key = c_.is_slope(strip) ? string(kSideNames[strip == 0 ? kRight : kLeft]) : c_.lanes[strip - 1].key;
            number = i;
          }
          const PlaceName name{what, nullptr, view(key), number, c_.is_slope(strip) ? 1 : 0};
          if (!add_vertex(name, p.x, p.y, p.z, corner)) {
            why = kTooFar;
            return false;
          }
          if (i == 0 || i == last) {
            ends_[end].append(corner);
          }
        }
        if (i > 0) {
          BodyParts::Edge edge;
          edge.from = corners.last();
          edge.to = corner;
          edge.tolerance = cut.tolerances[i - 1];
          if (edge.tolerance > 0) {
            parts_.edges.append(edge);
          }
          const CutPoint &q = cut.points[i - 1];
          /* the face goes round to the left where the road leaves the tile, and to the right where it enters */
          lines.append(end == 1 ? add_line(parts_.geometry, q.s, q.t, p.s, p.t) :
                                  add_line(parts_.geometry, p.s, p.t, q.s, q.t));
        }
        corners.append(corner);
      }
      cuts_[end].append(std::move(corners));
      cut_lines_[end].append(std::move(lines));
    }
  }
  return true;
}

/* ---- Between ---- */

double RoadNet::begin_at(int border, int piece) const
{
  const Border &b = c_.borders[border];
  return piece == 0 ? b.enter : piece == pieces() ? b.leave : c_.stations[piece - 1].at;
}

/* @p part goes from 0 at the beginning of the piece to 1. */
double RoadNet::place_on(int border, int piece, double part) const
{
  const double from = begin_at(border, piece), to = begin_at(border, piece + 1);
  return part == 1 ? to : from + (to - from) * part;
}

static Place place_of(const curves::Curve3 &line, double s)
{
  curves::Vec<3> p;
  line.eval(s, 0, &p, curves::Side::Above);
  return {p[0], p[1]};
}

/* Whether a border bends too far away from the straight line between two places. */
bool RoadNet::bends(int piece, double from, double to) const
{
  for (int border = 0; border < int(c_.borders.size()); border++) {
    const curves::Curve3 &line = *lines_[border];
    const double s0 = place_on(border, piece, from), s1 = place_on(border, piece, to);
    const Place a = place_of(line, s0), b = place_of(line, s1);
    const double x = b.x - a.x, y = b.y - a.y, square = x * x + y * y;
    const int looks = std::max(kLeastLooks, int((s1 - s0) / kLookGap));
    for (int i = 1; i <= looks; i++) {
      const Place p = place_of(line, s0 + (s1 - s0) * i / (looks + 1));
      const double t = square > 0 ? std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / square, 0.0, 1.0) : 0;
      if (distance_of(p, {a.x + t * x, a.y + t * y}) > kMostBow) {
        return true;
      }
    }
  }
  return false;
}

/* Halves the part with this number, of 2^depth, as often as it needs. */
void RoadNet::split(int piece, int depth, int64_t number, Vector<Split> &out) const
{
  const int64_t of = int64_t(1) << depth;
  if (depth == kMostSplits || !bends(piece, double(number) / double(of), double(number + 1) / double(of))) {
    return;
  }
  split(piece, depth + 1, 2 * number, out);
  out.append(Split{2 * number + 1, 2 * of});
  split(piece, depth + 1, 2 * number + 1, out);
}

bool RoadNet::add_corners(string &why)
{
  const int count = int(c_.borders.size());
  for (int border = 0; border < count; border++) {
    const string name = border_name(border);
    const auto add = [&](const char *kind, int piece, Split at, uint32_t &corner) {
      curves::Vec<3> p;
      const double s =
          at.number == 0 ? begin_at(border, piece) : place_on(border, piece, double(at.number) / double(at.of));
      lines_[border]->eval(s, 0, &p, curves::Side::Above);
      return add_vertex({kind, &begin_of(piece), view(name), at.number, at.of}, p[0], p[1], p[2], corner);
    };
    Vector<Vector<uint32_t>> all;
    uint32_t begin = ends_[0][border];
    for (int piece = 0; piece < pieces(); piece++) {
      Vector<uint32_t> own;
      own.append(begin);
      for (const Split at : splits_[piece]) {
        uint32_t corner = 0;
        if (!add("between", piece, at, corner)) {
          why = kTooFar;
          return false;
        }
        own.append(corner);
      }
      if (piece + 1 == pieces()) {
        begin = ends_[1][border];
      }
      else if (!add("station", piece + 1, Split(), begin)) {
        why = kTooFar;
        return false;
      }
      own.append(begin);
      all.append(std::move(own));
    }
    corners_.append(std::move(all));
  }
  return true;
}

void RoadNet::add_edges()
{
  for (int border = 0; border < int(c_.borders.size()); border++) {
    const int side = border == c_.foot(kLeft) ? kLeft : kRight;
    const bool is_foot = border == c_.foot(side);
    for (int piece = 0; piece < pieces(); piece++) {
      if (c_.is_open(piece)) {
        continue;
      }
      const Vector<uint32_t> &corners = corners_[border][piece];
      double from = begin_at(border, piece);
      for (int i = 0; i + 1 < int(corners.size()); i++) {
        const bool last = i + 2 == int(corners.size());
        const Split at = last ? Split{1, 1} : splits_[piece][i];
        BodyParts::Edge edge;
        edge.from = corners[i];
        edge.to = corners[i + 1];
        edge.curve = curves_.borders[border];
        edge.t0 = from;
        edge.t1 = from = place_on(border, piece, double(at.number) / double(at.of));
        edge.tolerance = is_foot ? c_.foot_tolerances[side][piece] : 0;
        parts_.edges.append(edge);
      }
    }
  }
  for (const Station &station : c_.stations) {
    Vector<PoolRef> there, back;
    for (int strip = 0; strip < c_.strips(); strip++) {
      const double right = c_.borders[strip].offset.eval(station.at),
                   left = c_.borders[strip + 1].offset.eval(station.at);
      there.append(add_line(parts_.geometry, station.at, right, station.at, left));
      back.append(add_line(parts_.geometry, station.at, left, station.at, right));
    }
    across_[0].append(std::move(there));
    across_[1].append(std::move(back));
  }
}

bool RoadNet::build(string &why)
{
  if (const char *error = add_curves(c_, parts_.geometry, curves_)) {
    why = error;
    return false;
  }
  for (const PoolRef border : curves_.borders) {
    lines_.append(curves::curve3(parts_.geometry, border));
  }
  if (!add_cuts(why)) {
    return false;
  }
  for (int piece = 0; piece < pieces(); piece++) {
    Vector<Split> splits;
    if (!c_.is_open(piece)) {
      split(piece, 0, 0, splits);
    }
    splits_.append(std::move(splits));
  }
  if (!add_corners(why)) {
    return false;
  }
  add_edges();
  return true;
}

/* ---- Round the faces ---- */

void RoadNet::along(int border, int piece, bool forward, Vector<Step> &out) const
{
  const Vector<uint32_t> &corners = corners_[border][piece];
  const int count = int(corners.size());
  for (int i = 0; i + 1 < count; i++) {
    out.append(Step{corners[forward ? i : count - 1 - i], curves_.lines[border]});
  }
}

void RoadNet::round_piece(int piece, int strip, Vector<Step> &out) const
{
  along(strip, piece, true, out);
  if (piece + 1 < pieces()) {
    out.append(Step{corners_[strip][piece + 1][0], across_[0][piece][strip]});
  }
  else {
    const Vector<uint32_t> &cut = cuts_[1][strip];
    for (int i = 0; i + 1 < int(cut.size()); i++) {
      out.append(Step{cut[i], cut_lines_[1][strip][i]});
    }
  }
  along(strip + 1, piece, false, out);
  if (piece > 0) {
    out.append(Step{corners_[strip + 1][piece][0], across_[1][piece - 1][strip]});
  }
  else {
    const Vector<uint32_t> &cut = cuts_[0][strip];
    for (int i = int(cut.size()) - 1; i > 0; i--) {
      out.append(Step{cut[i], cut_lines_[0][strip][i - 1]});
    }
  }
}

bool RoadNet::outline(Vector<OutlinePiece> &out) const
{
  for (int side = 0; side < kSides; side++) {
    const int border = c_.foot(side);
    const curves::XYOfCurve line(curves::curve3(parts_.geometry, curves_.borders[border]).release());
    litestl::util::Vector<double> places;
    if (!curves::flatten<2>(line, c_.borders[border].enter, c_.borders[border].leave, kOutlineFlatness, places)) {
      return false;
    }
    for (int i = 0; i + 1 < int(places.size()); i++) {
      out.append(OutlinePiece{place_of(*lines_[border], places[i]), place_of(*lines_[border], places[i + 1])});
    }
  }
  for (const Vector<Cut> &end : c_.cuts) {
    for (const Cut &cut : end) {
      for (int i = 0; i + 1 < int(cut.points.size()); i++) {
        const CutPoint &a = cut.points[i], &b = cut.points[i + 1];
        out.append(OutlinePiece{{a.x, a.y}, {b.x, b.y}});
      }
    }
  }
  return true;
}

} // namespace ubertopo::road
