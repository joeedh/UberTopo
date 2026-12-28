#pragma once

/* Bodies with curved faces for the tests of shape/ (docs/plans/2026-12-25-terrain-and-road.md, stage 2): small ones
 * made by hand, and the tile of gen/terrain_tile.h as BodyParts. All ids come from test_id(), so the op `test.body`
 * (shape_wires.h) can build them in a group. Lengths are in metres here, and in steps in the parts. */

#include "../gen/terrain_tile.h"
#include "shape_wires.h"

#include "ubertopo/shape/body/body_curves.h"

#include <map>

namespace ubertopo::test {

using litestl::attr::PoolRef;
using shape::BodyParts;

/** Collects the parts of one body. An error of a curve or a surface ends the test. */
class CurvedMaker {
public:
  static constexpr double kUnit = 8192;
  BodyParts parts;

  CurvedMaker()
  {
    curves::register_pools(parts.geometry);
    parts.skeleton_tolerance = kUnit / 64;
    parts.edge_tolerance = kUnit / 16;
  }
  static void need(const char *error)
  {
    if (error) {
      fprintf(stderr, "a test body can't be made: %s\n", error);
      exit(1);
    }
  }
  template <typename T> PoolRef add(const curves::KindOps &kind, const T &value)
  {
    return curves::store_interner(parts.geometry)(kind, value);
  }

  /** The vertex nearest to a point in steps. The same numbers give the same one. */
  uint32_t vertex_at(double x, double y, double z)
  {
    geom::Point<geom::Lattice> p;
    UT_CHECK(topo::round_point<geom::Lattice>(litestl::math::double3(x, y, z), p));
    const std::array<int64_t, 3> key = {int64_t(p[0].raw), int64_t(p[1].raw), int64_t(p[2].raw)};
    const auto [at, fresh] = vertex_.emplace(key, uint32_t(parts.vertices.size()));
    if (fresh) {
      parts.vertices.append(BodyParts::Vertex{test_id("vertex", key[0], key[1], key[2]), p});
    }
    return at->second;
  }
  /** One on the curve, at a parameter. */
  uint32_t vertex_on(PoolRef curve, double t)
  {
    curves::Vec<3> p;
    curves::curve3(parts.geometry, curve)->eval(t, 0, &p);
    return vertex_at(p[0], p[1], p[2]);
  }

  /** States the curve and the tolerance (in metres) of an edge, if nobody has yet. */
  void edge(uint32_t from, uint32_t to, PoolRef curve, double t0, double t1, double tolerance = 0)
  {
    if (edge_.emplace(std::minmax(from, to), 0).second) {
      parts.edges.append(BodyParts::Edge{from, to, curve, t0, t1, tolerance * kUnit});
    }
  }

  /** Ground with `count` by `count` samples, `apart` metres from each other, the first one at (x, y). */
  template <typename Height> PoolRef add_ground(double x, double y, int count, Height &&height, double apart = 5)
  {
    litestl::util::Vector<double> z;
    for (int j = 0; j < count; j++) {
      for (int i = 0; i < count; i++) {
        z.append(height(i, j) * kUnit);
      }
    }
    curves::Heightfield field;
    need(curves::Heightfield::make(x * kUnit, y * kUnit, apart * kUnit, uint32_t(count), uint32_t(count), z, field));
    return add(curves::heightfield_kind(), field);
  }
  /** The vertex of the ground at (x, y). */
  uint32_t vertex_on_ground(PoolRef ground, double x, double y)
  {
    const auto *field = parts.geometry.try_get<curves::HeightfieldPool>(ground);
    return vertex_at(x * kUnit, y * kUnit, curves::HeightfieldView(field).height(x * kUnit, y * kUnit));
  }
  /** The straight line between two of them, laid on the ground. */
  void drape(PoolRef ground, uint32_t from, uint32_t to)
  {
    const auto a = geom::to_double3<geom::Lattice>(parts.vertices[from].at);
    const auto b = geom::to_double3<geom::Lattice>(parts.vertices[to].at);
    curves::Drape3 curve;
    need(curves::Drape3::make(parts.geometry, ground, a[0], a[1], b[0], b[1], curve));
    edge(from, to, add(curves::drape3_kind(), curve), 0, 1);
  }
  PoolRef segment(double s0, double v0, double s1, double v1)
  {
    curves::Segment2 line;
    need(curves::Segment2::make(s0, v0, s1, v1, line));
    return add(curves::segment2_kind(), line);
  }

  /** A face with one loop. `lines` is empty, or has one for each corner. */
  template <typename... Id>
  void face(const char *name, PoolRef surface, const std::vector<uint32_t> &loop, const std::vector<PoolRef> &lines,
            const Id &...id)
  {
    BodyParts::Face f;
    f.id = test_id(name, id...);
    f.draw_key = ident::derive(ident::tag::ProcDraw, name, id...);
    f.loops = 1;
    f.surface = surface;
    parts.faces.append(f);
    parts.loop_sizes.append(uint32_t(loop.size()));
    for (size_t i = 0; i < loop.size(); i++) {
      parts.corners.append(loop[i]);
      parts.lines.append(lines.empty() ? PoolRef() : lines[i]);
    }
    names_.push_back(name);
  }
  /** What is behind every face, all in one space. */
  void fill()
  {
    const PersistentId space = test_id("inside");
    for (BodyParts::Face &f : parts.faces) {
      f.side[1] = space;
    }
    parts.inside.append({space, topo::Occupancy::Solid});
  }
  /** The parts, with the names of the faces as their classes and materials. */
  BodyParts finish()
  {
    std::map<std::string, uint32_t> number;
    for (const std::string &name : names_) {
      number[name] = 0;
    }
    uint32_t count = 0;
    for (auto &[name, at] : number) {
      at = count++;
      parts.classes.append(name.c_str());
      parts.materials.append(name.c_str());
    }
    for (size_t i = 0; i < names_.size(); i++) {
      parts.faces[int(i)].name = parts.faces[int(i)].material = number[names_[i]];
    }
    return std::move(parts);
  }

private:
  std::map<std::array<int64_t, 3>, uint32_t> vertex_;
  std::map<std::pair<uint32_t, uint32_t>, int> edge_;
  std::vector<std::string> names_;
};

/** Ground of `blocks` by `blocks` faces of 10 m, each with 2 by 2 cells. A solid one has walls and a bottom 5 m below
 * 0, and a sheet has the outside on both sides. With another @p size than 1 all lengths are as many times as large, the
 * tolerance of curves too. 5 m times the size has to be whole steps. */
inline BodyParts ground_body(int blocks, bool solid, double size = 1)
{
  CurvedMaker m;
  m.parts.skeleton_tolerance *= size;
  const PoolRef ground = m.add_ground(
      0, 0, 2 * blocks + 1, [&](int i, int j) { return size * ((7 * i + 5 * j) % 11) / 8.0; }, 5 * size);
  const auto corner = [&](int i, int j) { return m.vertex_on_ground(ground, 10 * size * i, 10 * size * j); };
  for (int j = 0; j < blocks; j++) {
    for (int i = 0; i < blocks; i++) {
      const std::vector<uint32_t> loop = {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)};
      for (int c = 0; c < 4; c++) {
        m.drape(ground, loop[c], loop[(c + 1) % 4]);
      }
      m.face("ground", ground, loop, {}, i, j);
    }
  }
  if (solid) {
    const double low = -5 * size * CurvedMaker::kUnit, far = 10 * size * blocks * CurvedMaker::kUnit;
    const uint32_t under[4] = {m.vertex_at(0, 0, low), m.vertex_at(far, 0, low), m.vertex_at(far, far, low),
                               m.vertex_at(0, far, low)};
    for (int side = 0; side < 4; side++) {
      std::vector<uint32_t> loop = {under[side], under[(side + 1) % 4]};
      for (int i = blocks; i >= 0; i--) {
        loop.push_back(side == 0 ? corner(i, 0) : side == 1 ? corner(blocks, i) :
                       side == 2 ? corner(blocks - i, blocks) : corner(0, blocks - i));
      }
      m.face("wall", PoolRef(), loop, {}, side);
    }
    m.face("bottom", PoolRef(), {under[3], under[2], under[1], under[0]}, {});
    m.fill();
  }
  return m.finish();
}

/** A road of 40 m in a slight bend: two lanes of 3 m with their middle 20 cm above their sides, in two pieces each.
 * Between it and the bumps beside it the ground is level, and a face of ground lies on each side. */
inline BodyParts road_body()
{
  namespace rt = gen::rt;
  CurvedMaker m;
  const PoolRef ground = m.add_ground(-5, -30, 13, [](int i, int j) {
    return j >= 4 && j <= 8 ? 0.0 : ((7 * i + 5 * j) % 11) / 8.0;
  });
  rt::RoadDef def;
  def.x0 = def.y0 = def.th0 = 0;
  def.segs = {{40, {1 / 512.0}}};
  def.length = 40;
  def.z = {{0, 20, 40}, {{0.25}, {0.25}}};
  def.left = def.right = {{rt::mconstant(3, 0, 40), rt::mconstant(-0.25 / 3, 0, 40)}};
  PoolRef line;
  curves::RoadBuild road;
  CurvedMaker::need(rt::build_road_def(m.parts.geometry, curves::store_interner(m.parts.geometry), def,
                                       gen::tile::kUnitLog2, line, road));
  const double at[3] = {0, 20 * CurvedMaker::kUnit, 40 * CurvedMaker::kUnit};
  uint32_t v[3][3]; /* by station and border */
  for (int s = 0; s < 3; s++) {
    for (int b = 0; b < 3; b++) {
      v[s][b] = m.vertex_on(road.carriers[b], at[s]);
    }
  }
  for (int s = 0; s < 2; s++) {
    for (int b = 0; b < 3; b++) {
      m.edge(v[s][b], v[s + 1][b], road.carriers[b], at[s], at[s + 1], b == 1 ? 0 : 1 / 64.0);
    }
    for (int b = 0; b < 2; b++) {
      const auto across = [&](int k, int from, int to) {
        return m.segment(at[k], road.borders[from].eval(at[k]), at[k], road.borders[to].eval(at[k]));
      };
      m.face("road", road.road, {v[s][b], v[s + 1][b], v[s + 1][b + 1], v[s][b + 1]},
             {road.pcurves[b], across(s + 1, b, b + 1), road.pcurves[b + 1], across(s, b + 1, b)}, s, b);
    }
  }
  for (int side = 0; side < 2; side++) {
    const int b = side == 0 ? 0 : 2;
    const double y = side == 0 ? -25 : 25;
    std::vector<uint32_t> loop = {m.vertex_on_ground(ground, 0, y), m.vertex_on_ground(ground, 45, y), v[2][b], v[1][b],
                                  v[0][b]};
    if (side == 1) {
      std::reverse(loop.begin(), loop.end());
    }
    for (int i = 0; i < 5; i++) {
      m.drape(ground, loop[i], loop[(i + 1) % 5]); /* the edges of the road have a curve already */
    }
    m.face("ground", ground, loop, {}, side);
  }
  return m.finish();
}

/** A road of 40 m that is level first and rises by 2 % after a joint in the middle. A straight cut at a slant across
 * the joint divides it into two faces, so the middle of the cut is 3 cm above the road. */
inline BodyParts cut_road_body(double tolerance = 1 / 32.0)
{
  namespace rt = gen::rt;
  CurvedMaker m;
  rt::RoadDef def;
  def.x0 = def.y0 = 0;
  def.th0 = 0.25;
  def.segs = {{40, {0.0}}};
  def.length = 40;
  def.z = {{0, 20, 40}, {{0}, {0, 0.02}}};
  def.left = {{rt::mconstant(6, 0, 40), rt::mconstant(0, 0, 40)}};
  def.right.clear();
  PoolRef line;
  curves::RoadBuild road;
  CurvedMaker::need(rt::build_road_def(m.parts.geometry, curves::store_interner(m.parts.geometry), def,
                                       gen::tile::kUnitLog2, line, road));
  constexpr double kUnit = CurvedMaker::kUnit;
  const double at[2][3] = {{0, 17 * kUnit, 40 * kUnit}, {0, 23 * kUnit, 40 * kUnit}};
  uint32_t v[2][3];
  for (int b = 0; b < 2; b++) {
    for (int s = 0; s < 3; s++) {
      v[b][s] = m.vertex_on(road.carriers[b], at[b][s]);
    }
    for (int s = 0; s < 2; s++) {
      m.edge(v[b][s], v[b][s + 1], road.carriers[b], at[b][s], at[b][s + 1]);
    }
  }
  if (tolerance > 0) {
    m.edge(v[1][1], v[0][1], PoolRef(), 0, 0, tolerance);
  }
  const auto across = [&](int s, int from) {
    return m.segment(at[from][s], from * 6 * kUnit, at[1 - from][s], (1 - from) * 6 * kUnit);
  };
  for (int s = 0; s < 2; s++) {
    m.face("road", road.road, {v[0][s], v[0][s + 1], v[1][s + 1], v[1][s]},
           {road.pcurves[0], across(s + 1, 0), road.pcurves[1], across(s, 1)}, s);
  }
  return m.finish();
}

/** The tile @p plan. Below the ground of a solid one is one space. */
inline BodyParts tile_parts(const gen::tile::TilePlan &plan, bool solid)
{
  CurvedMaker m;
  m.parts.geometry = plan.store;
  for (const auto &[id, at] : plan.verts) {
    m.parts.vertices.append(BodyParts::Vertex{test_id("vertex", id), at});
  }
  for (const gen::tile::TilePlan::Edge &e : plan.edges) {
    if (!e.curve.none() || e.tol > 0) {
      m.parts.edges.append(BodyParts::Edge{e.a, e.b, e.curve, e.t0, e.t1, e.tol});
    }
  }
  for (const gen::tile::TilePlan::Face &f : plan.faces) {
    std::vector<PoolRef> lines;
    for (size_t i = 0; i < f.loop.size(); i++) {
      const gen::tile::TilePlan::Side &side = f.sides[i];
      const bool forward = plan.edges[side.edge].a == f.loop[i];
      lines.push_back(!side.straight ? side.along : forward ? m.segment(side.s0, side.v0, side.s1, side.v1) :
                                                              m.segment(side.s1, side.v1, side.s0, side.v0));
    }
    const bool on_ground = curves::kind_of(f.surface) == &curves::heightfield_kind();
    m.face(f.surface.none() ? "wall" : on_ground ? "ground" : "road", f.surface, f.loop, lines, f.id);
  }
  if (solid) {
    m.fill();
  }
  return m.finish();
}

inline bool passes_body_check(const Body &body)
{
  shape::BodyIssue issue;
  const bool good = shape::check_body(body, issue);
  if (!good) {
    fprintf(stderr, "  the full check: %s; %u more\n", issue.text.c_str(), issue.others);
  }
  return good;
}

} // namespace ubertopo::test
