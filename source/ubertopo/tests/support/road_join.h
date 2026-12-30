#pragma once

/* What can be seen where the piece at the end of a drive meets the lane of the road: only their asphalt, and not the
 * gravel of the shoulder that goes on below them (docs/design/procedural-drive-joins-road.md). It is measured on the
 * triangles that a host draws, from above and with low rays. */

#include "road_apron.h"
#include "site_scene.h"

namespace ubertopo::test {

/** Lengths in metres. */
struct JoinSeen {
  /** From above: how much of a line along the drive shows something else than asphalt. */
  double above = 0;
  /** The same for rays that come 10 degrees above the surface, from the road and from the drive. */
  double from_road = 0, from_drive = 0;
  /** How far the other ground there is above the piece. Less than 0 is how much room is left. */
  double over = -HUGE_VAL;
  /** How far the piece is below the lane at the end that is hidden there. */
  double buried = HUGE_VAL;
  /** The largest step where the piece ends and the lane begins, and how high the piece is above the lane there. */
  double step = 0, lip = -HUGE_VAL;
  /** Where the lane begins to be seen, from the edge that the mouth has towards the road. */
  double first = HUGE_VAL, last = -HUGE_VAL;
};

/** The triangles near a join, and the first one that a ray meets. */
class NearTriangles {
public:
  /** Those that are in the box, seen from above, or partly in it. */
  void add(const Piece &p, const Box &box)
  {
    for (const Triangle &t : p.triangles) {
      const Box b = box_of(t);
      if (!in_plan(b, box)) {
        continue;
      }
      Near near{t, b, cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0])), {}, {},
                p.materials[size_t(t.material)] == "asphalt"};
      for (int c = 0; c < 3; c++) {
        near.side[c] = minus(t.v[(c + 1) % 3], t.v[c]);
        /* 0.1 micrometres beside a triangle still count, so that no ray falls between two */
        near.least[c] = -1e-7 * std::sqrt(dot(near.side[c], near.side[c]) * dot(near.normal, near.normal));
      }
      all_.push_back(near);
    }
  }
  /** Those of them in a smaller box that a ray can meet which is above the line from @p at in the direction @p way. */
  NearTriangles along_line(const Box &box, const std::array<double, 2> &at, const Vec &way) const
  {
    constexpr double kBeside = 0.001;
    const double length = std::hypot(way[0], way[1]);
    NearTriangles out;
    for (const Near &n : all_) {
      double lo = HUGE_VAL, hi = -HUGE_VAL;
      for (const Vec &v : n.t.v) {
        const double left = (way[0] * (v[1] - at[1]) - way[1] * (v[0] - at[0])) / length;
        lo = std::min(lo, left);
        hi = std::max(hi, left);
      }
      if (lo < kBeside && hi > -kBeside && in_plan(n.box, box)) {
        out.all_.push_back(n);
      }
    }
    return out;
  }
  bool is_asphalt(const Vec &from, const Vec &way) const
  {
    double nearest = HUGE_VAL;
    bool asphalt = false;
    for (const Near &n : all_) {
      const double facing = dot(n.normal, way);
      if (!(facing < 0)) {
        continue; /* seen from inside the body */
      }
      const double away = dot(n.normal, minus(n.t.v[0], from)) / facing;
      if (!(away > 0 && away < nearest)) {
        continue;
      }
      const Vec at = {from[0] + way[0] * away, from[1] + way[1] * away, from[2] + way[2] * away};
      bool inside = true;
      for (int c = 0; c < 3 && inside; c++) {
        inside = dot(cross(n.side[c], minus(at, n.t.v[c])), n.normal) >= n.least[c];
      }
      if (inside) {
        nearest = away;
        asphalt = n.is_asphalt;
      }
    }
    return asphalt;
  }

private:
  struct Near {
    Triangle t;
    Box box;
    Vec normal;
    Vec side[3];
    double least[3];
    bool is_asphalt;
  };
  static bool in_plan(const Box &a, const Box &b)
  {
    return a.lo[0] <= b.hi[0] && a.hi[0] >= b.lo[0] && a.lo[1] <= b.hi[1] && a.hi[1] >= b.lo[1];
  }
  std::vector<Near> all_;
};

/** @p line is the line of the drive's body. */
inline JoinSeen join_of(const road::Mouth &mouth, const shape::Path &line, const DrawnGround &piece,
                        const DrawnGround &ground)
{
  constexpr double kStep = 0.001, kNear = 0.15, kInside = 0.001, kBack = 0.5;
  const SecondSurface s(mouth, line);
  JoinSeen out;
  const double half = s.half_width() - kInside;
  const int across = int(std::ceil(2 * half / 0.05));
  const auto off_of = [&](int i) { return -half + 2 * half * i / across; };
  /* 1 m to both sides of the edge */
  const auto strip_at = [&](double off) {
    Box strip;
    for (const double u : {s.edge(off) - 2 * kBack, s.edge(off) + 2 * kBack}) {
      const auto p = s.place(off, u);
      strip.add({p[0], p[1], 0});
    }
    return strip;
  };
  Box around;
  for (int i = 0; i <= across; i++) {
    const Box strip = strip_at(off_of(i));
    around.add(strip.lo);
    around.add(strip.hi);
  }
  NearTriangles near_join;
  near_join.add(piece.piece(), around);
  near_join.add(ground.piece(), around);
  for (int i = 0; i <= across; i++) {
    const double off = off_of(i), edge = s.edge(off);
    double above = 0, last = 0, buried = -HUGE_VAL;
    bool was_lane = true;
    for (double u = edge - kNear; u < edge + kNear; u += kStep) {
      const auto p = s.place(off, u);
      const OnTop a = piece.at(p[0], p[1]), b = ground.at(p[0], p[1]);
      const bool is_lane = b.z > a.z;
      above += (is_lane ? b : a).material == "asphalt" ? 0 : kStep;
      if (b.material != "asphalt" && !a.material.empty()) {
        out.over = std::max(out.over, b.z - a.z);
      }
      if (b.material == "asphalt" && !a.material.empty()) {
        buried = b.z - a.z;
      }
      if (is_lane && !was_lane) {
        out.first = std::min(out.first, u - edge);
        out.last = std::max(out.last, u - edge);
        out.lip = std::max(out.lip, last - b.z);
        out.step = std::max(out.step, std::fabs(last - b.z));
      }
      was_lane = is_lane;
      last = std::max(a.z, b.z);
    }
    out.above = std::max(out.above, above);
    out.buried = std::min(out.buried, buried);
    const NearTriangles near =
        near_join.along_line(strip_at(off), s.place(off, edge), {mouth.toward_x, mouth.toward_y, 0});
    for (const int way : {1, -1}) {
      /* 10 degrees above the surface on the side that the rays come from */
      const double middle = s.height(off, edge), rise = (s.height(off, edge - way * kBack) - middle) / kBack;
      const double down = std::tan(std::atan(rise) + 10 * 3.14159265358979323846 / 180);
      const auto from = s.place(0, 0), to = s.place(0, way);
      const Vec ray = {to[0] - from[0], to[1] - from[1], -down};
      double seen = 0;
      for (double u = edge - kNear; u < edge + kNear; u += kStep) {
        const auto p = s.place(off, u - way * kBack);
        seen += near.is_asphalt({p[0], p[1], middle + down * kBack}, ray) ? 0 : kStep;
      }
      double &most = way > 0 ? out.from_drive : out.from_road;
      most = std::max(most, seen);
    }
  }
  return out;
}

/** What is wrong with a join, or "". */
inline std::string wrong_join(const JoinSeen &j)
{
  const auto in_mm = [](double v) { return std::to_string(v * 1000) + " mm"; };
  const double seen = std::max({j.above, j.from_road, j.from_drive});
  if (seen > 0) {
    return "other ground is seen between the piece and the lane: " + in_mm(seen);
  }
  /* the piece goes under the lane, and doesn't end above it */
  if (j.step > 0.002 || !(j.buried > 0)) {
    return "a step where the piece meets the lane: " + in_mm(std::max(j.step, -j.buried));
  }
  return "";
}

} // namespace ubertopo::test
