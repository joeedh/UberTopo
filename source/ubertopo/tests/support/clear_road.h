#pragma once

/* For the tests of corridor.keep_clear: a road on ground with level places, and what the triangles of the finished
 * ground say about each place. None of this uses the outline that the op calculates. */

#include "ground_level.h"
#include "placed_road.h"
#include "tile_bench.h"

namespace ubertopo::test {

/** A road that is fitted to ground with level places. */
struct ClearCase {
  RoadCase road;
  LevelPlaces places;
  /** Of terrain.level. */
  double slope = 1;
  /** The places in another order. */
  std::vector<int> order = {};
  /** Whether terrain.level gets the places too. */
  bool levels = true;
  /** Of corridor.keep_clear. */
  double distance = 0;
};

/** Without `keep` the outputs are 0 the ground with the road, 1 the corridor and 2 the ground alone, and
 * corridor.keep_clear doesn't run. With `keep`, output 0 holds the result of corridor.keep_clear, and output 1 holds
 * the input that corridor.fit passed to corridor.keep_clear. */
struct ClearBench : Bench {
  ClearBench(const ClearCase &c, bool keep)
  {
    table = &line_table();
    options.tier = RunTier::Strict;
    use_case(c, keep);
  }
  /** Another case. What stays the same doesn't run again. */
  void use_case(const ClearCase &c, bool keep)
  {
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = c.road.spacing;
    o.margin = c.road.margin;
    o.material = "soil";
    o.depth = 60;
    std::string ground = d.add("terrain.grid", {{"heights", heights_value(c.road.ground, *table)},
                                                {"spacing", number(o.spacing)},
                                                {"margin", whole(o.margin)}});
    LevelPlaces places = c.places;
    for (size_t i = 0; i < c.order.size(); i++) {
      places[i] = c.places[size_t(c.order[i])];
    }
    const PlaceNodes nodes = add_places(d, places, *table);
    if (c.levels && !places.empty()) {
      ground = add_level(d, ground, nodes, c.slope);
    }
    const std::string flat = add_line(d, c.road.points);
    const std::string curve = c.road.heights.empty() ? d.add("ground.follow", {{"terrain", ground},
                                                                              {"curve", flat},
                                                                              {"spacing", number(c.road.follow)},
                                                                              {"above", number(c.road.above)}}) :
                                                       add_heights(d, flat, c.road.heights);
    const std::string corridor = add_fit(d, ground, curve, add_lanes(d, c.road.lanes), c.road.fit);
    std::string body;
    if (keep) {
      d.out("corridor", d.add("corridor.keep_clear", {{"corridor", corridor},
                                                      {"places", nodes.places},
                                                      {"widths", nodes.widths},
                                                      {"depths", nodes.depths},
                                                      {"distance", number(c.distance)}}));
    }
    else {
      body = add_ground(d, ground, o);
      d.out("body", add_place(d, body, corridor));
    }
    d.out("corridor", corridor);
    if (!keep) {
      d.out("body", body);
    }
    use_defs(*this, {&d});
  }
  const Corridor &corridor(int output = 1) const
  {
    return static_cast<const Corridor &>(*r.outputs[output].object());
  }
  ObjectPtr body(int output = 0) const
  {
    return r.outputs[output].shared_object();
  }
  std::string error() const
  {
    return r.error.message.c_str();
  }
};

/** Whether the message names the place. */
inline bool names(const std::string &message, const LevelPlace &p)
{
  return message.find("\"" + p.key + "\"") != std::string::npos;
}

/** What a host draws under a place. */
struct DrawnPlace {
  static constexpr double kFar = 12;
  /** How far a triangle of the road is inside the place, in metres from its edge, or how far away it is as a number
   * below 0, which is -kFar at least. */
  double road = -kFar;
  /** The largest difference between the place's height and the ground beside the road. */
  double off = 0;
};

/** Triangles on top, once for all places. */
struct DrawnTop {
  struct Corner {
    double x, y, z;
  };
  struct Triangle {
    Corner v[3];
    bool is_road;
  };
  std::vector<Triangle> all;

  /** Every material other than @p ground (or the block's "earth") counts as road. */
  explicit DrawnTop(ObjectPtr body, bool only_road = false, const char *ground = "soil")
  {
    const shape::PlacedMesh m = mesh_of(std::move(body));
    for (size_t p = 0; p < m.parts.size(); p++) {
      const std::string material = m.materials[int(m.parts[int(p)].material)].c_str();
      if (material == "earth") {
        continue; /* the sides and the bottom */
      }
      for (uint32_t i = m.parts[int(p)].first_index; i < m.index_end(p); i += 3) {
        Triangle t;
        t.is_road = material != ground;
        if (only_road && !t.is_road) {
          break;
        }
        for (int c = 0; c < 3; c++) {
          const float *v = m.positions.data() + 3 * size_t(m.indices[int(i) + c]);
          t.v[c] = {v[0], v[1], v[2]};
        }
        all.push_back(t);
      }
    }
  }

  DrawnPlace under(const LevelPlace &p) const
  {
    const double angle = p.direction * 3.14159265358979323846 / 180, c = std::cos(angle), s = std::sin(angle);
    const double a = p.width / 2, b = p.depth / 2, reach = std::hypot(a, b) + 2 * DrawnPlace::kFar;
    DrawnPlace out;
    for (const Triangle &t : all) {
      double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30};
      for (const Corner &v : t.v) {
        const double x = v.x - p.x, y = v.y - p.y;
        lo[0] = std::min(lo[0], x);
        hi[0] = std::max(hi[0], x);
        lo[1] = std::min(lo[1], y);
        hi[1] = std::max(hi[1], y);
      }
      if (lo[0] > reach || lo[1] > reach || hi[0] < -reach || hi[1] < -reach) {
        continue;
      }
      std::vector<Corner> shape;
      for (const Corner &v : t.v) {
        const double x = v.x - p.x, y = v.y - p.y;
        shape.push_back({x * c + y * s, y * c - x * s, v.z});
      }
      if (t.is_road) {
        out.road = deepest(shape, a, b, out.road);
      }
      else {
        for (const Corner &v : clip(shape, a, b)) {
          out.off = std::max(out.off, std::fabs(v.z - p.height));
        }
      }
    }
    return out;
  }

private:
  static std::vector<Corner> clip(std::vector<Corner> shape, double a, double b)
  {
    for (int side = 0; side < 4 && !shape.empty(); side++) {
      const auto inside = [&](const Corner &v) {
        return side == 0 ? a - v.x : side == 1 ? a + v.x : side == 2 ? b - v.y : b + v.y;
      };
      std::vector<Corner> cut;
      for (size_t i = 0; i < shape.size(); i++) {
        const Corner p = shape[i], q = shape[(i + 1) % shape.size()];
        const double u = inside(p), v = inside(q), part = u / (u - v);
        if (u >= 0) {
          cut.push_back(p);
        }
        if ((u > 0 && v < 0) || (u < 0 && v > 0)) {
          cut.push_back({p.x + (q.x - p.x) * part, p.y + (q.y - p.y) * part, p.z + (q.z - p.z) * part});
        }
      }
      shape = cut;
    }
    return shape;
  }
  /* How far the shape reaches into the place, from `least` on: a smaller and smaller place, as long as there is
   * something in it. */
  static double deepest(const std::vector<Corner> &shape, double a, double b, double least)
  {
    double most = std::min(a, b);
    if (clip(shape, a - least, b - least).empty()) {
      return least;
    }
    for (int i = 0; i < 40; i++) {
      const double middle = (least + most) / 2;
      (clip(shape, a - middle, b - middle).empty() ? most : least) = middle;
    }
    return least;
  }
};

} // namespace ubertopo::test
