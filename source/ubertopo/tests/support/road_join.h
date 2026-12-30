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

/** The first thing that a ray meets, of the triangles in one narrow strip. */
class NearTriangles {
public:
  /** Those that rays in the upright plane through @p from and @p to can meet between the two. */
  void add(const Piece &p, const Vec &from, const Vec &to)
  {
    Box box;
    box.add({from[0], from[1], 0});
    box.add({to[0], to[1], 0});
    const double x = to[0] - from[0], y = to[1] - from[1], room = 1e-3 * std::hypot(x, y);
    const auto beside = [&](const Vec &v) { return x * (v[1] - from[1]) - y * (v[0] - from[0]); };
    for (const Triangle &t : p.triangles) {
      const Box b = box_of(t);
      if (b.lo[0] <= box.hi[0] && b.hi[0] >= box.lo[0] && b.lo[1] <= box.hi[1] && b.hi[1] >= box.lo[1]) {
        const double s[3] = {beside(t.v[0]), beside(t.v[1]), beside(t.v[2])};
        if ((s[0] > room && s[1] > room && s[2] > room) || (s[0] < -room && s[1] < -room && s[2] < -room)) {
          continue; /* a millimetre beside the plane or more */
        }
        all_.push_back({t, p.materials[size_t(t.material)] == "asphalt"});
      }
    }
  }
  bool is_asphalt(const Vec &from, const Vec &way) const
  {
    double nearest = HUGE_VAL;
    bool asphalt = false;
    for (const auto &[t, is] : all_) {
      const Vec a = minus(t.v[1], t.v[0]), b = minus(t.v[2], t.v[0]), n = cross(a, b), to = minus(t.v[0], from);
      const double facing = dot(n, way);
      if (!(facing < 0)) {
        continue; /* seen from inside the body */
      }
      const double away = dot(n, to) / facing;
      if (!(away > 0 && away < nearest)) {
        continue;
      }
      const Vec at = {from[0] + way[0] * away, from[1] + way[1] * away, from[2] + way[2] * away};
      bool inside = true;
      for (int c = 0; c < 3 && inside; c++) {
        /* 0.1 micrometres beside a triangle still count, so that no ray falls between two */
        const Vec side = minus(t.v[(c + 1) % 3], t.v[c]);
        inside = dot(cross(side, minus(at, t.v[c])), n) >= -1e-7 * std::sqrt(dot(side, side) * dot(n, n));
      }
      if (inside) {
        nearest = away;
        asphalt = is;
      }
    }
    return asphalt;
  }

private:
  std::vector<std::pair<Triangle, bool>> all_;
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
  for (int i = 0; i <= across; i++) {
    const double off = -half + 2 * half * i / across, edge = s.edge(off);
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
    const auto behind = s.place(off, edge - 2 * kBack), before = s.place(off, edge + 2 * kBack);
    NearTriangles near;
    near.add(piece.piece(), {behind[0], behind[1], 0}, {before[0], before[1], 0});
    near.add(ground.piece(), {behind[0], behind[1], 0}, {before[0], before[1], 0});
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
