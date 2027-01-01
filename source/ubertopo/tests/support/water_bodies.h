#pragma once

/* For the tests of water.body (docs/plans/2026-12-30-water/stage-2-body.md): what is drawn of a body, how high it is at a
 * place, and whether the drawn ground hides the sides of the water. All of it comes from the triangles alone. */

#include "cut_volume.h"
#include "shape_curved.h"
#include "water_cases.h"

#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::test {

/** A triangle with its corners in metres, counter-clockwise from the outside, and the class of its face. */
struct DrawnTriangle {
  Polygon corners;
  std::string name;
};

/** Describes the shape of a body that has one space (or several spaces that don't touch). */
class DrawnBody {
public:
  explicit DrawnBody(const Body &body)
  {
    topo::TessCache<geom::Lattice> cache;
    cache.build(body.k);
    const auto &names = *topo::attr::find<shape::FaceClassName>(body.k.faces.group());
    for (uint32_t f = 0; f < body.k.faces.live_count(); f++) {
      const auto face = cache.face(f);
      UT_CHECK(!face.tris.empty());
      for (const auto &t : face.tris) {
        DrawnTriangle out;
        out.name = body.classes[int(names[f])].c_str();
        for (int i = 0; i < 3; i++) {
          const auto &p = face.pts[t[i]];
          out.corners.push_back({metres(p[0]), metres(p[1]), metres(p[2])});
        }
        add(std::move(out));
      }
    }
  }

  const std::vector<DrawnTriangle> &triangles() const
  {
    return triangles_;
  }
  /** Whether each side of a triangle is the side of exactly one other, in the other direction. */
  bool is_closed() const
  {
    for (const auto &[side, faces] : sides_) {
      const auto other = sides_.find({side.second, side.first});
      if (faces.size() != 1 || other == sides_.end() || other->second.size() != 1) {
        return false;
      }
    }
    return true;
  }
  double volume() const
  {
    Polygons all;
    for (const DrawnTriangle &t : triangles_) {
      all.push_back(t.corners);
    }
    return volume_from(all, {0, 0, 0});
  }
  /** Of the triangles with this class, in plan. */
  double area(const char *name) const
  {
    double sum = 0;
    for (const DrawnTriangle &t : triangles_) {
      sum += t.name == name ? std::fabs(twice_area(t)) / 2 : 0;
    }
    return sum;
  }
  /** How high the highest triangle that faces up is over a place, or -HUGE_VAL if none is there. */
  double height(double x, double y) const
  {
    double best = -HUGE_VAL;
    const auto near = squares_.find({square(x), square(y)});
    if (near == squares_.end()) {
      return best;
    }
    for (const size_t at : near->second) {
      const Polygon &p = triangles_[at].corners;
      const double all = twice_area(triangles_[at]);
      double z = 0;
      bool inside = true;
      for (size_t i = 0; i < 3; i++) {
        const Spot &a = p[(i + 1) % 3], &b = p[(i + 2) % 3];
        const double share = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / all;
        inside = inside && share > -1e-9;
        z += share * p[i][2];
      }
      best = inside ? std::max(best, z) : best;
    }
    return best;
  }
  /** Calls @p visit(from, to) for each line between the surface of the water and its sides. */
  template <typename Visit> void each_rim(Visit &&visit) const
  {
    for (const auto &[side, faces] : sides_) {
      const auto other = sides_.find({side.second, side.first});
      if (other != sides_.end() && triangles_[faces[0]].name == "water" &&
          triangles_[other->second[0]].name == "water_side")
      {
        visit(side.first, side.second);
      }
    }
  }

private:
  static constexpr double kSquare = 2;
  template <typename T> static double metres(const T &v)
  {
    return double(v.raw) / terrain::kSteps;
  }
  static int square(double v)
  {
    return int(std::floor(v / kSquare));
  }
  /* Above 0 if it faces up. */
  static double twice_area(const DrawnTriangle &t)
  {
    const Polygon &p = t.corners;
    return (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]);
  }
  void add(DrawnTriangle t)
  {
    const size_t at = triangles_.size();
    double low[2] = {HUGE_VAL, HUGE_VAL}, high[2] = {-HUGE_VAL, -HUGE_VAL};
    for (size_t i = 0; i < 3; i++) {
      sides_[{t.corners[i], t.corners[(i + 1) % 3]}].push_back(at);
      for (size_t c = 0; c < 2; c++) {
        low[c] = std::min(low[c], t.corners[i][c]);
        high[c] = std::max(high[c], t.corners[i][c]);
      }
    }
    if (twice_area(t) > 0) {
      for (int x = square(low[0]); x <= square(high[0]); x++) {
        for (int y = square(low[1]); y <= square(high[1]); y++) {
          squares_[{x, y}].push_back(at);
        }
      }
    }
    triangles_.push_back(std::move(t));
  }

  std::vector<DrawnTriangle> triangles_;
  /* the triangles with a side from one corner to another */
  std::map<std::pair<Spot, Spot>, std::vector<size_t>> sides_;
  /* those that face up, by squares of the plan */
  std::map<std::pair<int, int>, std::vector<size_t>> squares_;
};

/** Whether the water has @p ends ends at the edge of the tile, which is at @p half_x and @p half_y, and whether they are
 * as they should be: each is 1/256 m inside the edge, so that it isn't in one plane with the side of the ground, and the
 * ground there is higher than its lower border. */
inline bool has_good_ends(const DrawnBody &water, const DrawnBody &ground, double half_x, double half_y, size_t ends)
{
  const double last[2] = {half_x - 1.0 / 256, half_y - 1.0 / 256};
  std::set<std::pair<size_t, bool>> found;
  std::map<std::pair<double, double>, double> foot;
  for (const DrawnTriangle &t : water.triangles()) {
    for (size_t c = 0; c < 2; c++) {
      bool is_end = t.name == "water_side";
      for (const Spot &p : t.corners) {
        if (std::fabs(p[c]) > last[c]) {
          return false;
        }
        is_end = is_end && p[c] == (t.corners[0][c] > 0 ? last[c] : -last[c]);
      }
      if (!is_end) {
        continue;
      }
      found.insert({c, t.corners[0][c] > 0});
      for (const Spot &p : t.corners) {
        const auto at = foot.emplace(std::pair{p[0], p[1]}, p[2]).first;
        at->second = std::min(at->second, p[2]);
      }
    }
  }
  for (const auto &[at, z] : foot) {
    if (!(ground.height(at.first, at.second) > z)) {
      return false;
    }
  }
  return found.size() == ends;
}

/** Measures the visible water sides, which appear where the drawn ground lies below the water beside it. The result
 * gives the visible length, the total length checked and the height. The measurement skips the edge of the tile, which
 * lies at @p half_x and @p half_y. */
struct ShoreGaps {
  double length = 0, all = 0, highest = 0;

  void add(const DrawnBody &water, const DrawnBody &ground, double half_x, double half_y)
  {
    water.each_rim([&](const Spot &a, const Spot &b) {
      /* the water ends about 4 mm before it */
      const auto on_edge = [](double p, double q, double half) { return p == q && std::fabs(p) > half - 0.01; };
      if (on_edge(a[0], b[0], half_x) || on_edge(a[1], b[1], half_y)) {
        return;
      }
      constexpr int kPlaces = 4;
      const double part = std::hypot(b[0] - a[0], b[1] - a[1]) / kPlaces;
      for (int i = 0; i < kPlaces; i++) {
        const double t = (i + 0.5) / kPlaces;
        const double open = a[2] - ground.height(a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]));
        all += part;
        if (open > 1e-3) {
          length += part;
          highest = std::max(highest, open);
        }
      }
    });
  }
};

/** The faces of a body by their ids: class, material and corners, those as numbers in the body's steps. */
inline std::map<PersistentId, std::string> faces_by_id(const Body &body)
{
  BodyParts parts;
  UT_CHECK(shape::parts_of(body, parts));
  std::map<PersistentId, std::string> out;
  int corner = 0, loop = 0;
  for (const BodyParts::Face &face : parts.faces) {
    std::set<std::string> places;
    for (uint32_t l = 0; l < face.loops; l++) {
      for (uint32_t i = 0; i < parts.loop_sizes[loop]; i++) {
        const auto &at = parts.vertices[int(parts.corners[corner++])].at;
        places.insert(" " + std::to_string(at[0].raw) + "," + std::to_string(at[1].raw) + "," +
                      std::to_string(at[2].raw));
      }
      loop++;
    }
    std::string text = std::string(parts.classes[int(face.name)].c_str()) + " " +
                       parts.materials[int(face.material)].c_str();
    for (const std::string &place : places) {
      text += place;
    }
    UT_CHECK(out.emplace(face.id, text).second);
  }
  return out;
}

/** The ids of its spaces but the outside, which all have to be solid. */
inline std::set<PersistentId> spaces_of(const Body &body)
{
  for (uint32_t i = 1; i < body.k.regions.live_count(); i++) {
    UT_CHECK(topo::occupancy(body.k, topo::RegionRef(i)) == topo::Occupancy::Solid);
  }
  BodyParts parts;
  UT_CHECK(shape::parts_of(body, parts));
  std::set<PersistentId> out;
  for (const auto &space : parts.inside) {
    out.insert(space.first);
  }
  UT_CHECK(out.size() + 1 == body.k.regions.live_count());
  return out;
}

} // namespace ubertopo::test
