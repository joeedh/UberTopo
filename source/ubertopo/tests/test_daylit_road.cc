/* The daylit-road acceptance case (plan P4c §6), built by gen/daylit_road.h
 * and gen/daylit_road_place.h in double and in Lattice:
 *  - the plan: every station daylights, at least four switches per side,
 *    fills and cuts of the intended depth, pinch angles above the
 *    threshold, a band of killed blocks from west to east;
 *  - the terrain and the placement validate (OnCommit, then Global), and
 *    certification needs no refinement in either type;
 *  - regions: the terrain and the corridor make one sheet shell;
 *  - radial degree 1 on the tile boundary and the corridor's end
 *    cross-sections, 2 on every other edge;
 *  - queries through FaceBvh: vertical rays at random xy each hit exactly
 *    one face, within face_surface_gap of H on terrain faces; oblique
 *    segments over kept terrain cross it as often as a dense march over H
 *    says, unless they pass within the gap bound;
 *  - edits: E1 a daylight edge split and joined back, keeping .e.tol; E2
 *    the road re-profiled in one transaction (replace_daylit), undone bit
 *    for bit and redone; E3 a terrain vertex moved, refused; E4 a terrain
 *    face split, refused;
 *  - freeze, write and read back; pinned content hashes; the same hashes at
 *    1 and 4 bands (Lattice); double and Lattice agree on the shape hash;
 *    the fits are bit-identical at 1 and 4 bands.
 * All of that is --whole (minutes). Without it, the Lattice build and its
 * re-profile have to give the pinned hashes, which stand for all the rest;
 * test_tess_cache_road builds the double.
 * Format-3 and format-4 reads are test_topo_legacy's (neither format can
 * hold a heightfield). */

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string_view>
#include <type_traits>
#include <vector>

#include "gen/daylit_road_place.h"
#include "support/edit_fixture.h"
#include "support/shape_hash.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_surface_gap.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/query/face_query.h"
#include "litestl/util/task.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using litestl::attr::PoolRef;
namespace dr = ubertopo::test::gen::dr;
namespace curves = ubertopo::curves;

namespace {

int scale_div()
{
  const char *e = getenv("LITESTL_TEST_SCALE_DIV");
  const int d = e ? atoi(e) : 1;
  return d > 0 ? d : 1;
}

struct Clock {
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double lap()
  {
    const auto t = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(t - t0).count();
    t0 = t;
    return s;
  }
};

template <geom::CoordType C> uint32_t radial_degree(const Complex<C> &k, EdgeRef e)
{
  uint32_t n = 0;
  k.for_each_radial(e, [&](CoedgeRef) { n++; });
  return n;
}

template <geom::CoordType C> bool on_terrain(const Complex<C> &k, FaceRef f, PoolRef field)
{
  return k.faces.template get<".f.surface">()[f.i] == field;
}

template <geom::CoordType C> geom::Point<C> point(double x, double y, double z)
{
  geom::Point<C> p;
  round_point<C>(litestl::math::double3(x, y, z), p);
  return p;
}

/* every edge's radial degree against the boundary the plan expects */
template <geom::CoordType C> void check_degrees(dr::Model<C> &m)
{
  const Complex<C> &k = m.k;
  const double tile = std::ldexp(dr::kTile, dr::Model<C>::ul2);
  std::vector<uint8_t> boundary(k.edges.capacity(), 0);
  /* the tile's edges: both ends on one tile side */
  k.edges.for_each_live([&](uint32_t e) {
    const auto vs = k.edge_verts(EdgeRef(e));
    const auto a = geom::to_double3<C>(k.pos(vs[0])), b = geom::to_double3<C>(k.pos(vs[1]));
    for (int ax = 0; ax < 2; ax++) {
      for (double v : {0.0, tile}) {
        if (a[ax] == v && b[ax] == v) {
          boundary[e] = 1;
        }
      }
    }
  });
  /* the tile-edge pieces and the corridor's end cross-sections */
  for (int side = 0; side < 2; side++) {
    boundary[m.west[side].i] = boundary[m.east[side].i] = 1;
    for (int i : {0, int(m.s.size()) - 1}) {
      if (m.ce[side][i]) {
        boundary[m.ce[side][i].i] = 1;
      }
    }
  }
  for (int i : {0, int(m.s.size()) - 1}) {
    for (const EdgeRef e : m.across[i]) {
      boundary[e.i] = 1;
    }
  }
  int bad = 0, n1 = 0, n2 = 0;
  k.edges.for_each_live([&](uint32_t e) {
    const uint32_t d = radial_degree(k, EdgeRef(e));
    bad += d != (boundary[e] ? 1u : 2u);
    n1 += d == 1;
    n2 += d == 2;
  });
  printf("  radial degree: %d edges at 1, %d at 2, %d unexpected\n", n1, n2, bad);
  UT_CHECK(bad == 0);
}

template <geom::CoordType C> void check_queries(dr::Model<C> &m, const dr::Plan &plan)
{
  const double u = std::ldexp(1.0, dr::Model<C>::ul2);
  Complex<C> &k = m.k;
  FaceBvh<C> bvh;
  bvh.build(k);
  const FaceQuery<C> fq(k, bvh);
  const curves::Heightfield *hf = k.geom.template try_get<curves::HeightfieldPool>(m.field);
  const curves::HeightfieldView hv(hf);
  Skeleton<C> sk(k);
  std::map<uint32_t, double> gap;
  auto gap_of = [&](FaceRef f) {
    auto it = gap.find(f.i);
    if (it == gap.end()) {
      it = gap.emplace(f.i, face_surface_gap<C>(k, f, sk)).first;
    }
    return it->second;
  };
  litestl::test::SplitMix64 rng(0xda71);
  /* vertical rays */
  const int rays = 10000 / scale_div();
  int not_one = 0, terrain = 0, off_gap = 0, bad_status = 0;
  double worst = 0;
  for (int r = 0; r < rays; r++) {
    const double x = (1 + rng.unit() * 1990) * u, y = (1 + rng.unit() * 1998) * u;
    litestl::util::Vector<Hit, 16> hs;
    const SegmentResult sr = fq.ordered_hits(point<C>(x, y, 400 * u), point<C>(x, y, -100 * u), RegionRef(), hs);
    bad_status += sr.status != SegmentStatus::Ok;
    not_one += hs.size() != 1;
    if (hs.size() == 1 && on_terrain(k, hs[0].face, m.field)) {
      terrain++;
      const double g = gap_of(hs[0].face), d = std::fabs(hs[0].pos[2] - hv.height(hs[0].pos[0], hs[0].pos[1]));
      off_gap += !(d <= g);
      worst = std::max(worst, g > 0 ? d / g : 0.0);
    }
  }
  printf("  %d vertical rays: %d on terrain, %d not hitting one face, %d off the gap bound (worst seen / bound %.3g), "
         "%d bad status\n",
         rays, terrain, not_one, off_gap, worst, bad_status);
  UT_CHECK(not_one == 0 && off_gap == 0 && bad_status == 0 && terrain > rays / 2);
  /* oblique segments over kept terrain blocks: the blocks' largest gap
   * bound decides which segments pass too near H to compare (the
   * conforming faces' long boundary triangles have far larger bounds) */
  double gmax = 0, gconf = 0;
  for (int b = 0; b < dr::kBlocks * dr::kBlocks; b++) {
    if (!plan.killed[b]) {
      gmax = std::max(gmax, gap_of(m.tf[b]));
    }
  }
  for (const FaceRef f : m.conform) {
    gconf = std::max(gconf, gap_of(f));
  }
  printf("  gap bounds: blocks up to %.3g m, conforming faces up to %.3g m\n", gmax / u, gconf / u);
  auto kept = [&](double x, double y) {
    const int i = int(std::floor(x / (dr::kBlock * u))), j = int(std::floor(y / (dr::kBlock * u)));
    return i >= 0 && j >= 0 && i < dr::kBlocks && j < dr::kBlocks && !plan.killed[j * dr::kBlocks + i];
  };
  const int segs = rays / 10;
  int compared = 0, skipped = 0, mismatched = 0, crossings = 0;
  for (int t = 0; t < segs; t++) {
    double p[3], q[3];
    bool ok = false;
    for (int tries = 0; tries < 100 && !ok; tries++) {
      p[0] = (5 + rng.unit() * 1990) * u;
      p[1] = (5 + rng.unit() * 1990) * u;
      const double ang = rng.unit() * 6.283185307179586, len = (50 + rng.unit() * 400) * u;
      q[0] = p[0] + len * std::cos(ang);
      q[1] = p[1] + len * std::sin(ang);
      ok = true;
      for (int s = 0; s <= 64 && ok; s++) {
        ok = kept(p[0] + (q[0] - p[0]) * s / 64, p[1] + (q[1] - p[1]) * s / 64);
      }
    }
    if (!ok) {
      continue;
    }
    p[2] = hv.height(p[0], p[1]) + (rng.unit() * 40 - 15) * u;
    q[2] = hv.height(q[0], q[1]) + (rng.unit() * 40 - 15) * u;
    const geom::Point<C> P = point<C>(p[0], p[1], p[2]), Q = point<C>(q[0], q[1], q[2]);
    const auto pd = geom::to_double3<C>(P), qd = geom::to_double3<C>(Q);
    /* the march over H: the band |z - H| <= 2 g holds the tessellation, so
     * each run of samples inside it that passes from one side to the other
     * is one crossing; a segment whose run returns to the side it came from
     * (a near-tangency), or that ends in the band, is skipped */
    const double band = 2 * gmax;
    int changes = 0, last_side = 0;
    bool in_band = false, clean = true;
    for (int s = 0; s <= 4000 && clean; s++) {
      const double a = s / 4000.0;
      const double x = pd[0] + a * (qd[0] - pd[0]), y = pd[1] + a * (qd[1] - pd[1]), z = pd[2] + a * (qd[2] - pd[2]);
      const double f = z - hv.height(x, y);
      const int side = f > band ? 1 : f < -band ? -1 : 0;
      if (side == 0) {
        clean = s > 0 && s < 4000;
        in_band = true;
        continue;
      }
      if (in_band) {
        if (side == last_side) {
          clean = false;
        }
        changes++;
        in_band = false;
      }
      last_side = side;
    }
    if (!clean) {
      skipped++;
      continue;
    }
    litestl::util::Vector<Hit, 16> hs;
    const SegmentResult sr = fq.ordered_hits(P, Q, RegionRef(), hs);
    int on_t = 0;
    for (const Hit &h : hs) {
      on_t += on_terrain(k, h.face, m.field);
    }
    compared++;
    crossings += changes;
    mismatched += sr.status != SegmentStatus::Ok || int(hs.size()) != changes || on_t != changes;
  }
  printf("  %d oblique segments: %d compared (%d crossings), %d skipped (tangent or ending within 2 x gap %.3g m), %d "
         "mismatched\n",
         segs, compared, crossings, skipped, 2 * gmax / u, mismatched);
  UT_CHECK(mismatched == 0 && compared > segs / 4 && crossings > 0);
}

bool has_code(const ValidationReport &rep, ValidateCode c)
{
  for (const auto &is : rep.issues) {
    if (is.code == c) {
      return true;
    }
  }
  return false;
}

struct Result {
  PersistentId terrain, road, regions, road2, regions2, shape;
};

template <geom::CoordType C> const char *place_failed(Editor<C> &ed, const char *what, EditCode c)
{
  fprintf(stderr, "%s: %s (%s), kind %d index %u\n", what, edit_code_name(c),
          ed.report().detail ? ed.report().detail : "", int(ed.report().kind), ed.report().index);
  ed.report().validation.print(stderr);
  return what;
}

/* E1: a daylight edge split at its middle and joined back keeps its .e.tol;
 * both edits undo. The edge is the first from the middle whose slope face
 * is projected: a pinch triangle is planar, and split_edge_at refuses to
 * make a planar face non-planar (NonPlanarFace, plan §12 W6). */
template <geom::CoordType C> void edit_split_join(Editor<C> &ed, dr::Model<C> &m, PersistentId before)
{
  size_t i = m.s.size() / 2;
  while (i + 1 < m.s.size() && m.k.face_proj_axis(m.sf[0][i]) < 0) {
    i++;
  }
  UT_CHECK(i + 1 < m.s.size());
  const EdgeRef e = m.de[0][i];
  const auto &tol = m.k.edges.template get<".e.tol">();
  const auto r = m.k.edges.template get<".e.range">()[e.i];
  const double t0 = tol[e.i];
  VertRef v;
  EdgeRef e2;
  if (ed.split_edge_at(e, 0.5 * (r[0] + r[1]), &v, &e2) != EditCode::Ok) {
    UT_CHECK(!"split_edge_at");
    place_failed(ed, "E1 split_edge_at", ed.report().code);
    return;
  }
  UT_CHECK(t0 > 0 && tol[e.i] == t0 && tol[e2.i] == t0);
  EdgeRef survivor;
  if (ed.join_edge(v, &survivor) != EditCode::Ok) {
    UT_CHECK(!"join_edge");
    place_failed(ed, "E1 join_edge", ed.report().code);
    return;
  }
  UT_CHECK(tol[survivor.i] == t0);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(m.k) == before);
}

/* E3 and E4: refused edits on kept terrain, the model unchanged */
template <geom::CoordType C> void edit_refused(Editor<C> &ed, dr::Model<C> &m, const dr::Plan &plan, PersistentId before)
{
  /* a block corner with all four blocks kept and projected: moving a
   * corner of a planar block is refused as NonPlanarFace before validation */
  auto kept = [&](int i, int j) { return i >= 0 && j >= 0 && i < dr::kBlocks && j < dr::kBlocks && !plan.killed[j * dr::kBlocks + i]; };
  int ci = -1, cj = -1;
  for (int j = 1; j < dr::kBlocks && ci < 0; j++) {
    for (int i = 1; i < dr::kBlocks && ci < 0; i++) {
      bool all = true;
      for (const auto &[a, b] : {std::array<int, 2>{i - 1, j - 1}, {i, j - 1}, {i - 1, j}, {i, j}}) {
        all = all && kept(a, b) && m.k.face_proj_axis(m.tf[b * dr::kBlocks + a]) >= 0;
      }
      if (all) {
        ci = i;
        cj = j;
      }
    }
  }
  UT_CHECK(ci > 0);
  const VertRef v = m.grid(ci, cj);
  geom::Point<C> p = m.k.pos(v);
  const auto d = geom::to_double3<C>(p);
  UT_CHECK(round_point<C>(litestl::math::double3(d[0], d[1], d[2] + std::ldexp(1.0, dr::Model<C>::ul2)), p));
  EXPECT_EDIT(ed, ed.set_position(v, p), EditCode::Invalid);
  UT_CHECK(has_code(ed.report().validation, ValidateCode::SurfaceGap));
  UT_CHECK(has_code(ed.report().validation, ValidateCode::CurveEndpoint));
  UT_CHECK(content_hash(m.k) == before);
  EXPECT_EDIT(ed, ed.split_face(m.tf[cj * dr::kBlocks + ci], m.grid(ci, cj), m.grid(ci + 1, cj + 1)),
              EditCode::SurfacedFace);
  UT_CHECK(content_hash(m.k) == before);
}

template <geom::CoordType C> Result test_daylit(const dr::Plan &plan, const dr::Plan &plan2)
{
  printf("%s:\n", geom::CoordTraits<C>::key);
  Result res;
  Clock clk;
  dr::Model<C> m;
  {
    const EditCode tc = dr::build_terrain(m);
    UT_CHECK(tc == EditCode::Ok);
    if (tc != EditCode::Ok) {
      fprintf(stderr, "build_terrain: %s\n", edit_code_name(tc));
      return res;
    }
  }
  res.terrain = content_hash(m.k);
  const double t_terrain = clk.lap();
  {
    const ValidationReport rep = validate(m.k, ValidateLevel::Global);
    UT_CHECK(rep.ok());
    if (!rep.ok()) {
      rep.print(stderr);
      return res;
    }
  }
  const double t_validate0 = clk.lap();
  EditorOptions opt;
  opt.validate = ValidateMode::OnCommit;
  Editor<C> ed(m.k, &m.j, nullptr, opt);
  const EditCode pc = dr::place_daylit(ed, m, plan);
  UT_CHECK(pc == EditCode::Ok);
  if (pc != EditCode::Ok) {
    place_failed(ed, "place_daylit", pc);
    return res;
  }
  res.road = content_hash(m.k);
  const double t_place = clk.lap();
  {
    const ValidationReport rep = validate(m.k, ValidateLevel::Global);
    UT_CHECK(rep.ok());
    if (!rep.ok()) {
      rep.print(stderr);
    }
  }
  const double t_validate = clk.lap();
  /* the certification holds in this type without refinement */
  UT_CHECK(m.dl[0].rounds == 1 && m.dl[1].rounds == 1);
  UT_CHECK(m.fit[0].work.end_pieces == 0 && m.fit[1].work.end_pieces == 0);
  /* one sheet shell */
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  uint32_t shells = 0;
  m.k.shells.for_each_live([&](uint32_t) { shells++; });
  UT_CHECK(shells == 1);
  res.regions = content_hash(m.k);
  const double t_regions = clk.lap();
  check_degrees(m);
  check_queries(m, plan);
  const double t_queries = clk.lap();
  /* E1, E3, E4 */
  edit_split_join(ed, m, res.regions);
  edit_refused(ed, m, plan, res.regions);
  /* E2: the re-profile, one transaction; undo restores the placed road bit
   * for bit and redo reproduces the new one */
  {
    const EditCode rc = dr::replace_daylit(ed, m, plan2);
    UT_CHECK(rc == EditCode::Ok);
    if (rc != EditCode::Ok) {
      place_failed(ed, "replace_daylit", rc);
      return res;
    }
    /* OnCommit validated everything the transaction touched */
    UT_CHECK(m.dl[0].rounds == 1 && m.dl[1].rounds == 1);
    res.road2 = content_hash(m.k);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    UT_CHECK(content_hash(m.k) == res.regions);
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    UT_CHECK(content_hash(m.k) == res.road2);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    res.regions2 = content_hash(m.k);
  }
  const double t_edits = clk.lap();
  /* freeze and I/O */
  {
    Complex<C> fz = m.k;
    const FreezeResult fr = freeze(fz);
    UT_CHECK(fr == FreezeResult::Ok);
    if (fr != FreezeResult::Ok) {
      fprintf(stderr, "freeze: %d\n", int(fr));
    }
    litestl::io::ByteWriter w;
    write(fz, w);
    Complex<C> back;
    litestl::io::ByteReader r(w.data(), w.size());
    UT_CHECK(read(back, r));
    /* the frozen copy is the validated model: equal content needs no
     * second validation */
    UT_CHECK(content_hash(back) == content_hash(fz));
  }
  const double t_io = clk.lap();
  res.shape = test::shape_hash(m.k);
  uint32_t faces = 0;
  m.k.faces.for_each_live([&](uint32_t) { faces++; });
  printf("  %zu stations, %u faces, %u shell(s); terrain {0x%016llxull, 0x%016llxull} road {0x%016llxull, "
         "0x%016llxull} road2 {0x%016llxull, 0x%016llxull}\n",
         m.s.size(), faces, shells, (unsigned long long)res.terrain.lo, (unsigned long long)res.terrain.hi,
         (unsigned long long)res.road.lo, (unsigned long long)res.road.hi, (unsigned long long)res.road2.lo,
         (unsigned long long)res.road2.hi);
  printf("  seconds: terrain %.2f, validate %.2f, place %.2f, validate %.2f, regions %.2f, queries %.2f, edits %.2f, "
         "io %.2f\n",
         t_terrain, t_validate0, t_place, t_validate, t_regions, t_queries, t_edits, t_io);
  return res;
}

/* the same build at a band count, without validation */
template <geom::CoordType C> Result build_unvalidated(const dr::Plan &plan, const dr::Plan &plan2, int bands)
{
  litestl::task::ScopedBandCount scope(bands);
  Result res;
  Clock clk;
  dr::Model<C> m;
  UT_CHECK(dr::build_terrain(m) == EditCode::Ok);
  res.terrain = content_hash(m.k);
  EditorOptions opt;
  opt.validate = ValidateMode::None;
  Editor<C> ed(m.k, &m.j, nullptr, opt);
  UT_CHECK(dr::place_daylit(ed, m, plan) == EditCode::Ok);
  res.road = content_hash(m.k);
  UT_CHECK(ed.rebuild_regions() == EditCode::Ok);
  res.regions = content_hash(m.k);
  UT_CHECK(dr::replace_daylit(ed, m, plan2) == EditCode::Ok);
  res.road2 = content_hash(m.k);
  UT_CHECK(ed.rebuild_regions() == EditCode::Ok);
  res.regions2 = content_hash(m.k);
  res.shape = test::shape_hash(m.k);
  printf("  %s at %d band(s), not validated: %.2f s\n", geom::CoordTraits<C>::key, bands, clk.lap());
  return res;
}

/* Pinned goldens (P4c W6): the terrain, the placed road, the road after
 * rebuild_regions and after E2, per coordinate type. A change means the
 * generator, a fit, a curve evaluation or the hash changed; re-pin only
 * with the reason. */
template <geom::CoordType C> void check_pinned(const Result &r)
{
  const bool lat = std::is_same_v<C, geom::Lattice>;
  const PersistentId terrain = lat ? PersistentId{0x900030b86c6ad8f4ull, 0x7e2efbbb0e709d6aull}
                                   : PersistentId{0x536b15d7249b3e1aull, 0x6f3cbdcb37251671ull};
  const PersistentId road = lat ? PersistentId{0xb83d217b2219f2f0ull, 0xc25b5e5f7cf03564ull}
                                : PersistentId{0xc80d86848660b28aull, 0xb071ae0bb9b07267ull};
  const PersistentId road2 = lat ? PersistentId{0x0c7cd93125206774ull, 0x7abf167b080a5451ull}
                                 : PersistentId{0xbbd1fd0a2c32c33full, 0xa929a473005d7464ull};
  UT_CHECK(r.terrain == terrain && r.road == road && r.road2 == road2);
}

bool same_fit(const curves::DaylightFit &a, const curves::DaylightFit &b)
{
  return a.d.equal(b.d) && a.g.equal(b.g) && a.switches.size() == b.switches.size() &&
         std::equal(a.switches.begin(), a.switches.end(), b.switches.begin());
}

/* E2's re-profile: +2 m over 300 m centred on one of side 0's switches,
 * the first whose footprint stays inside the placed band */
const char *plan_reprofile(const dr::Plan &plan, dr::Plan &plan2)
{
  for (const double sw : plan.fit[0].switches) {
    dr::PlanOptions o;
    o.bump = 2;
    o.at = std::floor(sw - 150);
    if (o.at < 50 || o.at + o.len > plan.def.length - 50) {
      continue;
    }
    dr::Plan p2;
    if (dr::plan_daylit(p2, o) != nullptr) {
      continue;
    }
    bool inside = true;
    for (size_t b = 0; b < p2.killed.size(); b++) {
      inside = inside && (!p2.killed[b] || plan.killed[b]);
    }
    if (!inside) {
      continue;
    }
    printf("E2: +2 m over [%.0f, %.0f] m; switches %zu / %zu, footprint inside the band\n", o.at, o.at + o.len,
           p2.fit[0].switches.size(), p2.fit[1].switches.size());
    p2.killed = plan.killed; /* placed into the band already killed */
    p2.n_killed = plan.n_killed;
    plan2 = std::move(p2);
    return nullptr;
  }
  return "no switch of side 0 takes the re-profile inside the band";
}

} // namespace

int main(int argc, char **argv)
{
  /* --quick: the plan section only (about a second); ctest's daylit gate (CMakeLists.txt) */
  bool quick = false, whole = false;
  for (int i = 1; i < argc; i++) {
    quick |= std::string_view(argv[i]) == "--quick";
    whole |= std::string_view(argv[i]) == "--whole";
  }
  dr::Plan plan;
  {
    litestl::task::ScopedBandCount scope(4);
    const char *e = dr::plan_daylit(plan);
    UT_CHECK(e == nullptr);
    if (e) {
      fprintf(stderr, "plan_daylit: %s\n", e);
      return ut_test_end();
    }
  }
  printf("plan: %zu stations, %d blocks killed, switches %d / %d, rounds %d / %d, max fill %.2f m, max cut %.2f m, "
         "pinch ratio %.3g\n",
         plan.stations.size(), plan.n_killed, int(plan.fit[0].switches.size()), int(plan.fit[1].switches.size()),
         plan.rounds[0], plan.rounds[1], plan.max_fill, plan.max_cut, plan.min_pinch_ratio);
  UT_CHECK(plan.fit[0].switches.size() >= 4 && plan.fit[1].switches.size() >= 4);
  UT_CHECK(plan.max_fill > 4 && plan.max_fill < 8 && plan.max_cut > 6 && plan.max_cut < 10);
  UT_CHECK(plan.fit[0].work.end_pieces == 0 && plan.fit[1].work.end_pieces == 0);
  /* the fits are bit-identical at one band */
  {
    litestl::task::ScopedBandCount scope(1);
    dr::Plan p1;
    UT_CHECK(dr::plan_daylit(p1) == nullptr);
    UT_CHECK(same_fit(p1.fit[0], plan.fit[0]) && same_fit(p1.fit[1], plan.fit[1]));
    UT_CHECK(p1.stations == plan.stations && p1.killed == plan.killed);
  }
  dr::Plan plan2;
  {
    const char *e = plan_reprofile(plan, plan2);
    UT_CHECK(e == nullptr);
    if (e) {
      fprintf(stderr, "plan_reprofile: %s\n", e);
      return ut_test_end();
    }
  }
  /* the switches move */
  UT_CHECK(!same_fit(plan2.fit[0], plan.fit[0]));
  if (quick) {
    return ut_test_end();
  }
  if (!whole) {
    const Result l = build_unvalidated<geom::Lattice>(plan, plan2, 4);
    check_pinned<geom::Lattice>(l);
    return ut_test_end();
  }
  Result d, l;
  {
    litestl::task::ScopedBandCount scope(4);
    d = test_daylit<double>(plan, plan2);
    l = test_daylit<geom::Lattice>(plan, plan2);
  }
  check_pinned<double>(d);
  check_pinned<geom::Lattice>(l);
  printf("shape %016llx / %016llx\n", (unsigned long long)d.shape.lo, (unsigned long long)l.shape.lo);
  UT_CHECK(d.shape == l.shape);
  {
    /* Lattice only: double's goldens are pinned, and the shape hash ties
     * its structure to Lattice's */
    const Result one = build_unvalidated<geom::Lattice>(plan, plan2, 1);
    UT_CHECK(one.terrain == l.terrain && one.road == l.road && one.regions == l.regions);
    UT_CHECK(one.road2 == l.road2 && one.regions2 == l.regions2);
  }
  return ut_test_end();
}
