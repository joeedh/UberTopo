#pragma once

/* A square tile of ground with one road, built directly with the bulk
 * Builder and without an editor (plan 2026-12-25-terrain-and-road, stage 1).
 * The plan's own generator comes in its stage 6. Until then this one gives
 * the benchmark (bench_terrain_tile) and the tests a tile of the same size
 * and make. Coordinates are Lattice, at the default 2^-13 m.
 *
 *  - The ground: dr::terrain_fn sampled every 5 m, one heightfield. Its
 *    faces are blocks of 50 m with drape3 edges.
 *  - The road: from the middle of the west side to the east side, which it
 *    meets at a right angle, with one bend to the left and one to the right.
 *    Two lanes and two shoulders are links of one road3 surface.
 *  - The slopes: one strip on each side, a road3 with two borders. Its foot
 *    lies sqrt(w^2 + (run * h)^2) from the road, where h is the height
 *    between the road's edge and the ground at the foot. So a strip is never
 *    narrower than w, and cut and fill need no special places.
 *  - Two closing faces on the heightfield, between a foot and the blocks.
 *  - If asked for, four walls and a bottom, which make the tile a solid.
 *
 * plan_tile makes the shape as plain lists (TilePlan), build_tile makes a
 * complex of them. A test can change the plan in between. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "daylit_road.h"
#include "ubertopo/curves/drape.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/regions.h"

namespace ubertopo::test::gen::tile {

namespace attr = litestl::attr;
namespace util = litestl::util;
using attr::PoolRef;
using ident::PersistentId;
using L = geom::Lattice;
using Point = geom::Point<L>;

inline constexpr int kUnitLog2 = 13; /* frame units per metre */
inline constexpr double kUnit = 1 << kUnitLog2;
inline constexpr double kBlock = dr::kBlock, kSampleStep = dr::kH;
inline constexpr int kSamplesPerBlock = int(kBlock / kSampleStep);

struct TileOptions {
  int blocks = 40;                   /* of 50 m, along each side */
  bool solid = true;                 /* with walls and a bottom */
  double wave = 7, wave_length = 520; /* m: the road's height above and below the ground */
  double verge = 1;                   /* m: the least width of a slope */
  double cut_run = 1.5, fill_run = 2; /* m of width for each m of height */
};

/** The tile as lists. An edge runs from vertex a to vertex b, and its curve's
 * parameter from t0 to t1. */
struct TilePlan {
  struct Edge {
    uint32_t a, b;
    PoolRef curve;
    double t0 = 0, t1 = 0, tol = 0;
  };
  /** A face's side: the edge, and its line on the surface: none, a pcurve
   * along the road (the same for each piece), or a straight line from
   * (s0, v0) at the edge's a to (s1, v1) at its b. */
  struct Side {
    uint32_t edge;
    PoolRef along;
    bool straight = false;
    double s0 = 0, v0 = 0, s1 = 0, v1 = 0;
  };
  struct Face {
    PersistentId id;
    PoolRef surface;
    std::vector<uint32_t> loop; /* corners. Side i runs from corner i */
    std::vector<Side> sides;
  };
  std::vector<std::pair<PersistentId, Point>> verts;
  std::vector<Edge> edges;
  std::vector<Face> faces;
  attr::PoolStore store;
  int stations = 0;

  TilePlan()
  {
    curves::register_pools(store);
  }
};

namespace detail {

using curves::Fn1D;
using curves::Vec;
using P2 = litestl::math::double2;

/** The road in metres: its line ends where x is the tile's size. */
inline const char *road_def(rt::RoadDef &d, const TileOptions &o, const curves::HeightfieldView &ground)
{
  using namespace curves;
  const double T = o.blocks * kBlock, k = 2 / T, lc = 0.064 * T, arc = 0.15 * T;
  d = rt::RoadDef();
  d.x0 = 0;
  d.y0 = 0.5 * T;
  d.th0 = 0;
  d.segs = {{0.15 * T, {0.0}}, {lc, {0.0, k / lc}}, {arc, {k}},   {lc, {k, -k / lc}}, {0.1 * T, {0.0}},
            {lc, {0.0, -k / lc}}, {arc, {-k}},      {lc, {-k, k / lc}}, {0.5 * T, {0.0}}};
  attr::PoolStore st;
  register_pools(st);
  util::Vector<CesaroSegment, 4> segs;
  double len = 0;
  for (const auto &[l, kappa] : d.segs) {
    segs.append({l, rt::frame_poly(kappa, 0, -1)});
    len += l;
  }
  Cesaro2 c;
  if (const char *e = Cesaro2::make(d.x0, d.y0, d.th0, segs, c)) {
    return e;
  }
  const PoolRef ref = store_interner(st)(cesaro2_kind(), c);
  const auto line = curve2(st, ref);
  double lo = 0, hi = len;
  for (int i = 0; i < 80; i++) {
    const double m = 0.5 * (lo + hi);
    Vec<2> p;
    line->eval(m, 0, &p);
    (p[0] <= T ? lo : hi) = m;
  }
  len = lo;
  auto target = [&](double s) {
    Vec<2> p;
    line->eval(std::clamp(s, 0.0, len), 0, &p);
    return ground.height(std::clamp(p[0], 0.0, T), p[1]) + o.wave * std::sin(6.283185307179586 * s / o.wave_length) - 1;
  };
  /* the heights: a cubic piece for each 50 m, each from where the last ended */
  const int n = std::max(1, int(std::lround(len / kBlock)));
  for (int i = 0; i <= n; i++) {
    d.z.breaks.push_back(i == n ? len : i * kBlock);
  }
  auto grade = [&](double s) {
    const double a = std::max(0.0, s - 0.5), b = std::min(len, s + 0.5);
    return (target(b) - target(a)) / (b - a);
  };
  double z = target(0);
  for (int i = 0; i < n; i++) {
    const double a = d.z.breaks[i], b = d.z.breaks[i + 1];
    d.z.pieces.push_back(dr::hermite_m(z, target(b), grade(a), grade(b), b - a));
    z = dr::mpiece_end(d.z.pieces.back(), a, b);
  }
  d.length = len;
  const rt::MFn fall = rt::mconstant(-0.02, 0, len);
  d.left = {{rt::mconstant(3.5, 0, len), fall}, {rt::mconstant(2, 0, len), fall}};
  d.right = d.left;
  /* stations: every piece of the heights, and every segment's end that is
   * more than 2 m from one */
  d.breaks = d.z.breaks;
  double s = 0;
  for (const auto &sg : d.segs) {
    s += sg.first;
    const auto near = [&](double b) { return std::fabs(b - s) < 2; };
    if (s < len && std::none_of(d.breaks.begin(), d.breaks.end(), near)) {
      d.breaks.push_back(s);
    }
  }
  std::sort(d.breaks.begin(), d.breaks.end());
  return nullptr;
}

/** A slope's foot: its distance from the reference and its height, both along
 * the road, in frame units. */
struct Foot {
  Fn1D border, height;
};

/** Fits side @p side's foot (0 right, 1 left) by cubic pieces that are split
 * until they are near enough to the wanted foot and to the ground. */
inline const char *fit_foot(const curves::Curve2 &line, const Fn1D &hinge, const Fn1D &hinge_z, int side,
                            const curves::HeightfieldView &ground, const std::vector<double> &stations, double size,
                            const TileOptions &o, Foot &out)
{
  using namespace curves;
  const double sign = side == 0 ? -1 : 1, w = o.verge * kUnit, len = stations.back();
  auto ground_at = [&](double s, double t) {
    Vec<2> p[2];
    line.eval(s, 1, p);
    return ground.height(std::clamp(p[0][0] - t * p[1][1], 0.0, size), std::clamp(p[0][1] + t * p[1][0], 0.0, size));
  };
  bool found = true;
  auto wanted = [&](double s) { /* the first distance at which the slope meets the ground */
    const double b = hinge.eval(s), z = hinge_z.eval(s);
    auto beyond = [&](double x) {
      const double h = z - ground_at(s, b + sign * x), r = (h > 0 ? o.fill_run : o.cut_run) * h;
      return x * x >= w * w + r * r;
    };
    double lo = w, hi = w;
    while (!beyond(hi)) {
      lo = hi;
      hi += kUnit;
      if (hi > 60 * kUnit) {
        found = false;
        return hi;
      }
    }
    for (int i = 0; i < 60 && hi > lo; i++) {
      const double m = 0.5 * (lo + hi);
      (beyond(m) ? hi : lo) = m;
    }
    return hi;
  };
  /* cubic pieces through f at the knots, with f's slopes there */
  auto pieces = [&](auto &&f, const std::vector<double> &knots, Fn1D &fn) {
    const double e = kUnit / 64;
    auto slope = [&](double s) {
      const double a = std::max(0.0, s - e), b = std::min(len, s + e);
      return (f(b) - f(a)) / (b - a);
    };
    util::Vector<double, 2> br;
    util::Vector<Poly, 1> ps;
    double a = f(knots[0]);
    br.append(knots[0]);
    for (size_t i = 0; i + 1 < knots.size(); i++) {
      const double s0 = knots[i], s1 = knots[i + 1];
      const std::vector<double> c = dr::hermite_m(a, f(s1), slope(s0), slope(s1), s1 - s0);
      a = dr::mpiece_end(c, s0, s1);
      br.append(s1);
      ps.append(Poly::exact(c.data(), 4));
    }
    return Fn1D::make(br, ps, fn);
  };
  std::vector<double> knots;
  for (size_t i = 0; i + 1 < stations.size(); i++) {
    const double a = stations[i], b = stations[i + 1];
    const int n = std::max(1, int(std::ceil((b - a) / (4 * kUnit))));
    for (int j = 0; j < n; j++) {
      knots.push_back(a + (b - a) * j / n);
    }
  }
  knots.push_back(len);
  for (int round = 0; round < 10; round++) {
    Fn1D dist;
    if (const char *e = pieces(wanted, knots, dist)) {
      return e;
    }
    if (!found) {
      return "a slope finds no ground within 60 m";
    }
    if (const char *e = Fn1D::add(hinge, sign > 0 ? dist : road_detail::negated(dist), out.border)) {
      return e;
    }
    auto on_ground = [&](double s) { return ground_at(s, out.border.eval(s)); };
    if (const char *e = pieces(on_ground, knots, out.height)) {
      return e;
    }
    std::vector<double> more;
    for (size_t i = 0; i + 1 < knots.size(); i++) {
      const double a = knots[i], b = knots[i + 1];
      bool split = false;
      for (const double q : {0.2, 0.4, 0.6, 0.8}) {
        const double s = a + q * (b - a);
        split = split || std::fabs(out.height.eval(s) - on_ground(s)) > kUnit / 256 ||
                std::fabs(dist.eval(s) - wanted(s)) > 0.05 * kUnit;
      }
      more.push_back(a);
      if (split) {
        more.push_back(0.5 * (a + b));
      }
    }
    more.push_back(len);
    if (more.size() == knots.size()) {
      return nullptr;
    }
    knots = more;
  }
  return "a slope can't be fitted";
}

} // namespace detail

inline PersistentId tile_root()
{
  return ident::derive_generator(PersistentId{}, "terrain_tile");
}

/** The tile @p o asks for, as lists. nullptr on success. */
inline const char *plan_tile(const TileOptions &o, TilePlan &p)
{
  using namespace curves;
  using detail::P2;
  const int N = o.blocks, samples = N * kSamplesPerBlock + 1;
  const double size = N * kBlock * kUnit;
  const PersistentId root = tile_root();
  auto intern = store_interner(p.store);
  /* the ground */
  auto field_at = [&](int unit_log2, Heightfield &hf) {
    util::Vector<double> z;
    for (int j = 0; j < samples; j++) {
      for (int i = 0; i < samples; i++) {
        z.append(std::ldexp(double(dr::terrain_h16(i, j)), unit_log2 - 4));
      }
    }
    return Heightfield::make(0, 0, std::ldexp(kSampleStep, unit_log2), samples, samples, z, hf);
  };
  Heightfield metres, units;
  if (const char *e = field_at(0, metres)) {
    return e;
  }
  if (const char *e = field_at(kUnitLog2, units)) {
    return e;
  }
  const PoolRef field = intern(heightfield_kind(), units);
  const HeightfieldView ground(&units);
  /* the road and its slopes */
  rt::RoadDef def;
  if (const char *e = detail::road_def(def, o, HeightfieldView(&metres))) {
    return e;
  }
  PoolRef ref;
  RoadBuild rb;
  if (const char *e = rt::build_road_def(p.store, intern, def, kUnitLog2, ref, rb)) {
    return e;
  }
  std::vector<double> stn;
  for (const double s : def.breaks) {
    stn.push_back(std::ldexp(s, kUnitLog2));
  }
  const int S = int(stn.size()), R = int(rb.borders.size()), B = R + 2; /* border 0 and B - 1 are the feet */
  p.stations = S;
  std::vector<Fn1D> border(B), height(B);
  std::vector<PoolRef> carrier(B);
  for (int b = 0; b < R; b++) {
    border[b + 1] = rb.borders[b];
    height[b + 1] = rb.heights[b];
    carrier[b + 1] = rb.carriers[b];
  }
  PoolRef slope[2], slope_pc[2][2]; /* [side][inner, outer] */
  const auto line = curve2(p.store, ref);
  for (int side = 0; side < 2; side++) {
    const int foot = side == 0 ? 0 : B - 1, hinge = side == 0 ? 1 : B - 2;
    detail::Foot f;
    if (const char *e =
            detail::fit_foot(*line, border[hinge], height[hinge], side, ground, stn, size, o, f))
    {
      return e;
    }
    border[foot] = f.border;
    height[foot] = f.height;
    util::Vector<Fn1D, 2> bs, zs;
    for (const int b : {std::min(foot, hinge), std::max(foot, hinge)}) {
      bs.append(border[b]);
      zs.append(height[b]);
    }
    Road3 r;
    Offset2 off;
    Alignment3 al;
    Graph2 g;
    if (const char *e = Road3::make(p.store, ref, bs, zs, r)) {
      return e;
    }
    if (const char *e = Offset2::make(p.store, ref, f.border, off)) {
      return e;
    }
    if (const char *e = Alignment3::make(p.store, intern(offset2_kind(), off), f.height, al)) {
      return e;
    }
    if (const char *e = Graph2::make(f.border, g)) {
      return e;
    }
    slope[side] = intern(road3_kind(), r);
    carrier[foot] = intern(alignment3_kind(), al);
    slope_pc[side][0] = rb.pcurves[side == 0 ? 0 : R - 1];
    slope_pc[side][1] = intern(graph2_kind(), g);
  }
  /* vertices and edges. Two vertices have at most one edge between them */
  bool rounds = true;
  auto vertex = [&](const PersistentId &id, double x, double y, double z) {
    Point q;
    rounds = topo::round_point<L>(litestl::math::double3(x, y, z), q) && rounds;
    p.verts.push_back({id, q});
    return uint32_t(p.verts.size() - 1);
  };
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> at;
  auto edge = [&](uint32_t a, uint32_t b, PoolRef c = PoolRef(), double t0 = 0, double t1 = 0, double tol = 0) {
    const auto [it, fresh] = at.emplace(std::minmax(a, b), uint32_t(p.edges.size()));
    if (fresh) {
      p.edges.push_back({a, b, c, t0, t1, tol});
    }
    return it->second;
  };
  const char *err = nullptr;
  auto drape = [&](uint32_t a, uint32_t b) { /* the straight line from a to b, laid on the ground */
    if (const auto it = at.find(std::minmax(a, b)); it != at.end()) {
      return it->second;
    }
    const auto pa = geom::to_double3<L>(p.verts[a].second), pb = geom::to_double3<L>(p.verts[b].second);
    Drape3 d;
    if (const char *e = Drape3::make(p.store, field, pa[0], pa[1], pb[0], pb[1], d)) {
      err = e;
    }
    return edge(a, b, intern(drape3_kind(), d), 0, 1);
  };
  /* the road's corners, [station][border] */
  std::vector<std::vector<uint32_t>> rv(S, std::vector<uint32_t>(B));
  for (int b = 0; b < B; b++) {
    const auto c = curve3(p.store, carrier[b]);
    for (int i = 0; i < S; i++) {
      Vec<3> q;
      c->eval(stn[i], 0, &q);
      rv[i][b] = vertex(ident::derive_generator(root, "rv", i, b), q[0], q[1], q[2]);
    }
  }
  auto along = [&](int i, int b) {
    const bool foot = b == 0 || b == B - 1;
    return edge(rv[i][b], rv[i + 1][b], carrier[b], stn[i], stn[i + 1], foot ? kUnit / 64 : 0);
  };
  for (int i = 0; i + 1 < S; i++) {
    for (int b = 0; b + 1 < B; b++) {
      const int side = b == 0 ? 0 : 1;
      const bool is_slope = b == 0 || b == B - 2;
      const PoolRef right = is_slope ? slope_pc[side][side == 0 ? 1 : 0] : rb.pcurves[b - 1];
      const PoolRef left = is_slope ? slope_pc[side][side == 0 ? 0 : 1] : rb.pcurves[b];
      auto across = [&](int k) {
        return TilePlan::Side{edge(rv[k][b], rv[k][b + 1]), PoolRef(), true, stn[k], border[b].eval(stn[k]),
                              stn[k],                       border[b + 1].eval(stn[k])};
      };
      TilePlan::Face f;
      f.id = ident::derive_generator(root, "rf", i, b);
      f.surface = is_slope ? slope[side] : rb.road;
      f.loop = {rv[i][b], rv[i + 1][b], rv[i + 1][b + 1], rv[i][b + 1]};
      f.sides = {{along(i, b), right}, across(i + 1), {along(i, b + 1), left}, across(i)};
      p.faces.push_back(std::move(f));
    }
  }
  /* the blocks that the road needs, 10 m more on each side: one run of rows
   * in each column, first[i] to last[i] */
  std::vector<int> first(N, N), last(N, -1);
  const int steps = int(stn.back() / kUnit);
  for (int k = 0; k <= steps; k++) {
    const double s = stn.back() * k / steps;
    Vec<2> q[2];
    line->eval(s, 1, q);
    const double t0 = border[0].eval(s) - 10 * kUnit, t1 = border[B - 1].eval(s) + 10 * kUnit;
    const int m = int((t1 - t0) / (2 * kUnit)) + 1;
    for (int j = 0; j <= m; j++) {
      const double t = t0 + (t1 - t0) * j / m;
      const double x = (q[0][0] - t * q[1][1]) / (kBlock * kUnit), y = (q[0][1] + t * q[1][0]) / (kBlock * kUnit);
      const int i = std::clamp(int(std::floor(x)), 0, N - 1);
      first[i] = std::min(first[i], int(std::floor(y)));
      last[i] = std::max(last[i], int(std::floor(y)));
    }
  }
  for (int i = 0; i < N; i++) {
    if (first[i] < 1 || last[i] > N - 2) {
      return "the road comes too near to the tile's south or north side";
    }
  }
  /* the grid's corners that a block or a closing face uses, made when asked for */
  std::vector<uint32_t> grid((N + 1) * (N + 1), topo::NONE);
  auto corner = [&](int i, int j) {
    uint32_t &v = grid[j * (N + 1) + i];
    if (v == topo::NONE) {
      v = vertex(ident::derive_generator(root, "tv", i, j), i * kBlock * kUnit, j * kBlock * kUnit,
                 std::ldexp(double(dr::terrain_h16(kSamplesPerBlock * i, kSamplesPerBlock * j)), kUnitLog2 - 4));
    }
    return v;
  };
  auto on_ground = [&](const PersistentId &id, const std::vector<uint32_t> &loop) {
    TilePlan::Face f;
    f.id = id;
    f.surface = field;
    f.loop = loop;
    for (size_t q = 0; q < loop.size(); q++) {
      f.sides.push_back({drape(loop[q], loop[(q + 1) % loop.size()]), PoolRef()});
    }
    p.faces.push_back(std::move(f));
  };
  for (int j = 0; j < N; j++) {
    for (int i = 0; i < N; i++) {
      if (j < first[i] || j > last[i]) {
        on_ground(ident::derive_generator(root, "tf", i, j),
                  {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)});
      }
    }
  }
  /* the closing faces: along the blocks' steps, and back along the foot */
  for (int side = 0; side < 2; side++) {
    std::vector<uint32_t> loop;
    for (int i = 0; i < N; i++) {
      const int row = side == 0 ? first[i] : last[i] + 1;
      const int before = i == 0 ? row : side == 0 ? first[i - 1] : last[i - 1] + 1;
      for (int j = before; j != row; j += row > before ? 1 : -1) {
        if (j != before) {
          loop.push_back(corner(i, j));
        }
      }
      if (row != before || i == 0) {
        loop.push_back(corner(i, row));
      }
      loop.push_back(corner(i + 1, row));
    }
    for (int i = S; i-- > 0;) {
      loop.push_back(rv[i][side == 0 ? 0 : B - 1]);
    }
    if (side == 1) {
      std::reverse(loop.begin(), loop.end());
    }
    on_ground(ident::derive_generator(root, "conform", side), loop);
  }
  if (o.solid) {
    double low = INFINITY;
    for (const double z : units.z) {
      low = std::min(low, z);
    }
    const double z = std::floor(low / kUnit - 20) * kUnit;
    const uint32_t bv[4] = {vertex(ident::derive_generator(root, "bv", 0), 0, 0, z),
                            vertex(ident::derive_generator(root, "bv", 1), size, 0, z),
                            vertex(ident::derive_generator(root, "bv", 2), size, size, z),
                            vertex(ident::derive_generator(root, "bv", 3), 0, size, z)};
    /* the upper side of each wall, counter-clockwise seen from above */
    std::vector<uint32_t> top[4];
    for (int i = 0; i <= N; i++) {
      top[0].push_back(corner(i, 0));
      top[2].push_back(corner(N - i, N));
    }
    for (int e = 0; e < 2; e++) { /* west, east */
      std::vector<uint32_t> &t = top[e == 0 ? 3 : 1];
      const int col = e == 0 ? 0 : N, block = e == 0 ? 0 : N - 1;
      for (int j = 0; j <= first[block]; j++) {
        t.push_back(corner(col, j));
      }
      t.insert(t.end(), rv[e == 0 ? 0 : S - 1].begin(), rv[e == 0 ? 0 : S - 1].end());
      for (int j = last[block] + 1; j <= N; j++) {
        t.push_back(corner(col, j));
      }
    }
    std::reverse(top[3].begin(), top[3].end());
    auto flat = [&](const PersistentId &id, const std::vector<uint32_t> &loop) {
      TilePlan::Face f;
      f.id = id;
      f.loop = loop;
      for (size_t q = 0; q < loop.size(); q++) {
        f.sides.push_back({edge(loop[q], loop[(q + 1) % loop.size()]), PoolRef()});
      }
      p.faces.push_back(std::move(f));
    };
    for (int c = 0; c < 4; c++) {
      std::vector<uint32_t> loop = {bv[c], bv[(c + 1) % 4]};
      loop.insert(loop.end(), top[c].rbegin(), top[c].rend());
      flat(ident::derive_generator(root, "wall", c), loop);
    }
    flat(ident::derive_generator(root, "bottom"), {bv[3], bv[2], bv[1], bv[0]});
  }
  if (!rounds) {
    return "a corner lies outside the coordinates' range";
  }
  return err;
}

/** The tile @p p as a complex, with surfaces, curves and tolerances. Its
 * spaces aren't found yet (topo::build_regions). nullptr on success. */
inline const char *build_tile(const TilePlan &p, topo::Complex<L> &k)
{
  using namespace topo;
  Builder<L> b;
  std::vector<uint32_t> keys;
  for (const auto &[id, q] : p.verts) {
    keys.push_back(b.vertex(id, q));
  }
  const auto key = [](const PersistentId &id) { return std::make_pair(id.hi, id.lo); };
  std::map<std::pair<uint64_t, uint64_t>, uint32_t> face_at, vert_at;
  for (size_t v = 0; v < p.verts.size(); v++) {
    vert_at[key(p.verts[v].first)] = uint32_t(v);
  }
  for (size_t f = 0; f < p.faces.size(); f++) {
    face_at[key(p.faces[f].id)] = uint32_t(f);
    std::vector<uint32_t> loop;
    for (const uint32_t v : p.faces[f].loop) {
      loop.push_back(keys[v]);
    }
    const uint32_t n = uint32_t(loop.size());
    b.face(p.faces[f].id, std::span<const uint32_t>(loop.data(), n), std::span<const uint32_t>(&n, 1));
  }
  BuildReport rep;
  BuildPolicy pol;
  pol.allow_projectable_faces = true;
  if (!b.build(k, rep, pol)) {
    return rep.issues.size() ? build_code_name(rep.issues[0].code) : "the builder refused the tile";
  }
  k.geom = p.store;
  k.global.get<".g.skeleton_tol">().set(0, std::ldexp(1.0, dr::kSkeletonTolLog2 + kUnitLog2));
  k.global.get<".g.max_edge_tol">().set(0, std::ldexp(1.0, dr::kMaxEdgeTolLog2 + kUnitLog2));
  auto intern = curves::store_interner(k.geom);
  std::vector<uint32_t> vert_of(k.verts.capacity());
  k.verts.for_each_live([&](uint32_t v) { vert_of[v] = vert_at[key(k.vert_id(VertRef(v)))]; });
  bool ok = true;
  k.faces.for_each_live([&](uint32_t fi) {
    const TilePlan::Face &f = p.faces[face_at[key(k.face_id(FaceRef(fi)))]];
    k.faces.get<".f.surface">().set(fi, f.surface);
    k.for_each_loop(FaceRef(fi), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const uint32_t from = vert_of[k.start_vert(c).i];
        const size_t i = size_t(std::find(f.loop.begin(), f.loop.end(), from) - f.loop.begin());
        if (i == f.loop.size()) {
          ok = false;
          return;
        }
        const TilePlan::Side &sd = f.sides[i];
        const TilePlan::Edge &e = p.edges[sd.edge];
        const EdgeRef er = k.edge_of(c);
        const bool same = vert_of[k.edge_verts(er)[0].i] == e.a;
        if (!e.curve.none()) {
          k.edges.get<".e.curve">().set(er.i, e.curve);
          const litestl::math::double2 forward(e.t0, e.t1), back(e.t1, e.t0);
          k.edges.get<".e.range">().set(er.i, same ? forward : back);
          k.edges.get<".e.tol">().set(er.i, e.tol);
        }
        PoolRef pc = sd.along;
        if (sd.straight) {
          curves::Segment2 sg;
          ok = !(same ? curves::Segment2::make(sd.s0, sd.v0, sd.s1, sd.v1, sg)
                      : curves::Segment2::make(sd.s1, sd.v1, sd.s0, sd.v0, sg)) &&
               ok;
          pc = intern(curves::segment2_kind(), sg);
        }
        k.coedges.get<".c.pcurve">().set(c.i, pc);
      });
    });
  });
  return ok ? nullptr : "a corner of the complex isn't in the plan";
}

} // namespace ubertopo::test::gen::tile
