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
 *    says, unless they pass within the gap bound. */

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#include "gen/daylit_road_place.h"
#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_surface_gap.h"
#include "ubertopo/topo/query/face_query.h"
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
  const int segs = 1000 / scale_div();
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

template <geom::CoordType C> void test_daylit(const dr::Plan &plan)
{
  printf("%s:\n", geom::CoordTraits<C>::key);
  Clock clk;
  dr::Model<C> m;
  {
    const EditCode tc = dr::build_terrain(m);
    UT_CHECK(tc == EditCode::Ok);
    if (tc != EditCode::Ok) {
      fprintf(stderr, "build_terrain: %s\n", edit_code_name(tc));
      return;
    }
  }
  const double t_terrain = clk.lap();
  {
    const ValidationReport rep = validate(m.k, ValidateLevel::Global);
    UT_CHECK(rep.ok());
    if (!rep.ok()) {
      rep.print(stderr);
      return;
    }
  }
  const double t_validate0 = clk.lap();
  EditorOptions opt;
  opt.validate = ValidateMode::OnCommit;
  Editor<C> ed(m.k, &m.j, nullptr, opt);
  const EditCode pc = dr::place_daylit(ed, m, plan);
  UT_CHECK(pc == EditCode::Ok);
  if (pc != EditCode::Ok) {
    fprintf(stderr, "place_daylit: %s (%s), kind %d index %u\n", edit_code_name(pc),
            ed.report().detail ? ed.report().detail : "", int(ed.report().kind), ed.report().index);
    ed.report().validation.print(stderr);
    return;
  }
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
  const double t_regions = clk.lap();
  check_degrees(m);
  check_queries(m, plan);
  const double t_queries = clk.lap();
  uint32_t faces = 0;
  m.k.faces.for_each_live([&](uint32_t) { faces++; });
  printf("  %zu stations, %u faces, %u shell(s); seconds: terrain %.2f, validate %.2f, place %.2f, validate %.2f, "
         "regions %.2f, queries %.2f\n",
         m.s.size(), faces, shells, t_terrain, t_validate0, t_place, t_validate, t_regions, t_queries);
}

} // namespace

int main()
{
  dr::Plan plan;
  const char *e = dr::plan_daylit(plan);
  UT_CHECK(e == nullptr);
  if (e) {
    fprintf(stderr, "plan_daylit: %s\n", e);
    return ut_test_end();
  }
  printf("plan: %zu stations, %d blocks killed, switches %d / %d, rounds %d / %d, max fill %.2f m, max cut %.2f m, "
         "pinch ratio %.3g\n",
         plan.stations.size(), plan.n_killed, int(plan.fit[0].switches.size()), int(plan.fit[1].switches.size()),
         plan.rounds[0], plan.rounds[1], plan.max_fill, plan.max_cut, plan.min_pinch_ratio);
  UT_CHECK(plan.fit[0].switches.size() >= 4 && plan.fit[1].switches.size() >= 4);
  UT_CHECK(plan.max_fill > 4 && plan.max_fill < 8 && plan.max_cut > 6 && plan.max_cut < 10);
  UT_CHECK(plan.fit[0].work.end_pieces == 0 && plan.fit[1].work.end_pieces == 0);
  test_daylit<double>(plan);
  test_daylit<geom::Lattice>(plan);
  return ut_test_end();
}
