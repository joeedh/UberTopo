#pragma once

/* For the tests of corridor.place: a graph with a whole road in its ground, and a check of the body that is made (P10
 * in docs/plans/2026-12-25-terrain-and-road/proof.md). */

#include "road_corridor.h"
#include "shape_curved.h"

#include "ubertopo/gen/road/place/place_corridor.h"

namespace ubertopo::test {

/** A road and the ground that it goes into. */
struct PlaceCase {
  RoadCase road;
  /** In samples. */
  int64_t block = 5;
  double depth = 40;
  bool full = false;
};

inline std::string add_ground_for(DefMaker &d, const std::string &terrain, const PlaceCase &c)
{
  GroundOptions o;
  o.block = c.block;
  o.depth = c.depth;
  return add_ground(d, terrain, o);
}
inline Value check_value(bool full)
{
  Value out;
  out.type = line_table().find_type(shape::kBodyCheckType);
  out.i = full;
  return out;
}
inline std::string add_place(DefMaker &d, const std::string &ground, const std::string &corridor, bool full = false)
{
  return d.add("corridor.place", {{"ground", ground}, {"corridor", corridor}, {"check", check_value(full)}});
}

/** The outputs: 0 the body with the road, 1 the table of its new faces, 2 the ground alone, 3 the corridor. The nodes
 * 1 and 2 of the definition d1 are terrain.grid and curve.alignment. */
struct PlacedBench : RoadBench {
  explicit PlacedBench(const PlaceCase &c)
  {
    DefMaker d(*table, "d1");
    const RoadNodes road = add_road(d, c.road);
    const std::string ground = add_ground_for(d, road.terrain, c);
    const std::string placed = add_place(d, ground, road.corridor, c.full);
    d.out("body", placed);
    d.out("coll", other_output(placed, "faces"));
    d.out("body", ground);
    d.out("corridor", road.corridor);
    use_defs(*this, {&d});
  }
  const Body &body(int output = 0) const
  {
    return static_cast<const Body &>(*r.outputs[output].object());
  }
  const Collection &faces() const
  {
    return coll(1);
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[3].object());
  }
};

inline BodyParts parts_for(const Body &body)
{
  BodyParts out;
  UT_CHECK(shape::parts_of(body, out));
  return out;
}
inline bool is_on_top(std::string_view face_class)
{
  return face_class != terrain::kBottomClass && face_class != terrain::kSideClass;
}

/** What check_placed() counted. */
struct PlacedFacts {
  int blocks = 0, removed = 0, pieces = 0, walls = 0;
};

/** Compares a placed road with the ground that it went into. Every face on top has a positive area seen from above,
 * and together they have the tile's. An edge that only one of them has lies on the edge of the tile, and those edges
 * together are as long as it. The tile's corners are corners of the faces. The blocks that stay are those of the
 * ground with their ids, at least 10 m from the feet, and there are two faces of ground beside the road.
 *
 * With gaps there is one face of ground beside the road, with a hole for each part of the road between two gaps. The
 * walls at the ends of the gaps have no area seen from above, and close the steps between the road and that ground.
 *
 * Returns what is wrong, or nothing. */
inline std::string check_placed(const Body &ground, const Corridor &c, const Body &placed, PlacedFacts &facts)
{
  using Spot3 = std::array<int64_t, 3>;
  const BodyParts was = parts_for(ground), now = parts_for(placed);
  const auto at = [](const BodyParts &parts, uint32_t v) {
    const auto &p = parts.vertices[int(v)].at;
    return Spot3{int64_t(p[0].raw), int64_t(p[1].raw), int64_t(p[2].raw)};
  };
  const auto class_of = [](const BodyParts &parts, int f) { return view(parts.classes[int(parts.faces[f].name)]); };
  int64_t hx = 0, hy = 0;
  for (uint32_t v = 0; v < was.vertices.size(); v++) {
    hx = std::max(hx, at(was, v)[0]);
    hy = std::max(hy, at(was, v)[1]);
  }

  /* the feet, every metre */
  const RoadPlaces places(c);
  std::vector<Spot> feet;
  for (int side = 0; side < road::kSides; side++) {
    const road::Border &foot = c.borders[c.foot(side)];
    const int count = int((foot.leave - foot.enter) * kStepSize) + 1;
    for (int i = 0; i <= count; i++) {
      const double s = foot.enter + (foot.leave - foot.enter) * i / count;
      feet.push_back(places.at(s, foot.offset.eval(s)));
    }
  }
  std::map<PersistentId, int> blocks;
  for (int f = 0; f < int(was.faces.size()); f++) {
    blocks[was.faces[f].id] = is_on_top(class_of(was, f));
    facts.removed += is_on_top(class_of(was, f));
  }

  std::map<std::pair<uint32_t, uint32_t>, int> edges;
  std::set<std::pair<int64_t, int64_t>> tops;
  std::set<PersistentId> faces;
  int64_t area = 0;
  const int gaps = int(c.gaps().size());
  std::vector<int> first_corner = {0}; /* by loop */
  for (int l = 0; l < int(now.loop_sizes.size()); l++) {
    first_corner.push_back(first_corner.back() + int(now.loop_sizes[l]));
  }
  int next_loop = 0, beside = 0;
  for (int f = 0; f < int(now.faces.size()); f++) {
    const int first_loop = next_loop;
    next_loop += int(now.faces[f].loops);
    const std::string_view name = class_of(now, f);
    const bool is_wall = name == road::kWallClass, is_new = !blocks.count(now.faces[f].id);
    const bool is_beside = is_new && name == terrain::kBlockClass;
    if (int(now.faces[f].loops) != (is_beside ? std::max(gaps, 1) : 1)) {
      return "a face has a wrong number of loops";
    }
    faces.insert(now.faces[f].id);
    const auto old = blocks.find(now.faces[f].id);
    if (!is_on_top(class_of(now, f))) {
      if (old == blocks.end() || old->second) {
        return "a side or the bottom has a new id";
      }
      continue;
    }
    int64_t own = 0;
    double low_x = 1e30, high_x = -1e30, low_y = 1e30, high_y = -1e30;
    for (int l = 0; l < int(now.faces[f].loops); l++) {
      const int first = first_corner[size_t(first_loop + l)], size = int(now.loop_sizes[first_loop + l]);
      for (int i = 0; i < size; i++) {
        const uint32_t v = now.corners[first + i], w = now.corners[first + (i + 1) % size];
        const Spot3 a = at(now, v), b = at(now, w);
        own += a[0] * b[1] - a[1] * b[0];
        tops.insert({a[0], a[1]});
        if (!edges.emplace(std::pair(v, w), 1).second) {
          return "two faces on top have an edge in the same direction";
        }
        low_x = std::min(low_x, a[0] * kStepSize);
        high_x = std::max(high_x, a[0] * kStepSize);
        low_y = std::min(low_y, a[1] * kStepSize);
        high_y = std::max(high_y, a[1] * kStepSize);
      }
    }
    if (is_wall) {
      if (own != 0) {
        return "a wall isn't upright";
      }
      facts.walls++;
      continue;
    }
    if (own <= 0) {
      return "a face on top has no area seen from above";
    }
    area += own;
    if (is_new) {
      beside += is_beside;
      facts.pieces += !is_beside;
      continue;
    }
    facts.blocks++;
    facts.removed--;
    for (const Spot &p : feet) {
      const double x = std::max({low_x - p.x, p.x - high_x, 0.0}), y = std::max({low_y - p.y, p.y - high_y, 0.0});
      if (std::hypot(x, y) < 9.9) {
        return "a block is less than 10 m from the road";
      }
    }
  }
  if (faces.size() != size_t(now.faces.size())) {
    return "two faces have one id";
  }
  if (area != 8 * hx * hy) {
    return "the faces on top don't have the area of the tile";
  }
  if (beside != (gaps > 0 ? 1 : 2) || facts.pieces != c.strips() * (int(c.stations.size()) + 1 - gaps) ||
      facts.walls != 2 * c.strips() * gaps)
  {
    return "a wrong number of new faces";
  }
  int64_t around = 0;
  for (const auto &[edge, one] : edges) {
    if (edges.count({edge.second, edge.first})) {
      continue;
    }
    const Spot3 a = at(now, edge.first), b = at(now, edge.second);
    const bool on_edge = (a[0] == b[0] && std::abs(a[0]) == hx) || (a[1] == b[1] && std::abs(a[1]) == hy);
    if (!on_edge) {
      return "an edge inside the tile has only one face on top";
    }
    around += std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]);
  }
  if (around != 4 * (hx + hy)) {
    return "the edge of the tile isn't covered once";
  }
  for (const int x : {-1, 1}) {
    for (const int y : {-1, 1}) {
      if (!tops.count({x * hx, y * hy})) {
        return "a corner of the tile is missing";
      }
    }
  }
  const auto &k = placed.k;
  if (k.regions.live_count() != 2 || topo::occupancy(k, topo::RegionRef(1)) != topo::Occupancy::Solid) {
    return "it isn't one solid space";
  }
  return "";
}

} // namespace ubertopo::test
