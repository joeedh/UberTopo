/* TessOverlay and its in-face Lawson flips (topo/tess_overlay.h; plan
 * 2026-12-02-uv-generation §4.3, P3, W10a), in double, float and Lattice:
 *  - the flip test on hand-made quads, and its symmetry;
 *  - the overlay never writes the base: the cache it was made from and its
 *    own copy keep their pages and bytes through write() and flip();
 *  - F3 (sheared planar rhombi): every T(f) diagonal fails the 3-D test, the
 *    flips fix all 16, each flipped face stays tiled (tess_check.h), and the
 *    chart set's operator set takes the flipped triangles (apply_overlay);
 *  - F4 (non-planar quads): nothing is cloned;
 *  - the loop-head permutation probe: the flipped triangles, as triples of
 *    vertex persistent IDs, are the same on every case of the default sweep;
 *  - the same overlay for 1, 2 and 8 bands; a stale base; the cap;
 *  - over every case point and coordinate type: every flipped face stays
 *    tiled, and how often the cap binds (printed; the long run adds the
 *    heavy points).
 *
 * Usage: test_tess_overlay [--long] */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "litestl/math/detmath.h"
#include "litestl/util/task.h"
#include "support/tess_check.h"
#include "support/uv_probe.h"
#include "support/uv_sample.h"
#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using test::UvBuildReport;
using test::UvTestMesh;
using test::uvcases::CaseOut;
using test::uvcases::CaseRun;
using test::uvcases::Coord;
namespace util = litestl::util;
namespace uvcases = test::uvcases;

namespace {

/* ---- a built mesh ---- */

template <geom::CoordType C> struct Built {
  topo::Complex<C> k;
  UvBuildReport rep;
  topo::TessCache<C> tc;
  bool ok = false;

  Built(const UvTestMesh &m, const geom::TileFrame &frame = {})
  {
    ok = test::build_complex(m, k, rep, frame);
    if (ok) {
      tc.build(k);
    }
  }
};

template <geom::CoordType C> constexpr Coord coord_of()
{
  if constexpr (std::is_same_v<C, double>) {
    return Coord::Double;
  }
  else if constexpr (std::is_same_v<C, float>) {
    return Coord::Float;
  }
  else {
    return Coord::Lattice;
  }
}

bool generate(const char *id, uint32_t point, CaseOut &o)
{
  CaseRun run;
  run.def = uvcases::find_case(id);
  run.point = point;
  return run.def && uvcases::generate(run, o);
}

/* the cot test of W5 (test_uv_cases.cc), with eps = 0: the interior edges
 * of the planar Ok faces' triangles (the overlay's) that fail cot a + cot b
 * < 0 */
template <geom::CoordType C> uint32_t count_nondelaunay(const topo::Complex<C> &k, const topo::TessOverlay<C> &ov)
{
  uint32_t n = 0;
  for (uint32_t f = 0; f < ov.rows(); f++) {
    if (ov.status(f) != topo::TessFaceStatus::Ok || k.face_proj_axis(topo::FaceRef(f)) >= 0) {
      continue;
    }
    const topo::TessFace<C> e = ov.face(f);
    auto cot = [&](uint32_t a, uint32_t b, uint32_t c) {
      const double3 pa = geom::to_double3<C>(e.pts[a]), pb = geom::to_double3<C>(e.pts[b]),
                    pc = geom::to_double3<C>(e.pts[c]);
      const double3 u(pa[0] - pc[0], pa[1] - pc[1], pa[2] - pc[2]), v(pb[0] - pc[0], pb[1] - pc[1], pb[2] - pc[2]);
      const double dot = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
      const double cx = u[1] * v[2] - u[2] * v[1], cy = u[2] * v[0] - u[0] * v[2], cz = u[0] * v[1] - u[1] * v[0];
      return dot / std::sqrt(cx * cx + cy * cy + cz * cz);
    };
    const auto &tris = e.tris;
    for (uint32_t s = 0; s < uint32_t(tris.size()); s++) {
      for (uint32_t t = s + 1; t < uint32_t(tris.size()); t++) {
        for (int i = 0; i < 3; i++) {
          const uint32_t a = tris[s][i], b = tris[s][(i + 1) % 3], c = tris[s][(i + 2) % 3];
          for (int j = 0; j < 3; j++) {
            if (tris[t][j] == b && tris[t][(j + 1) % 3] == a) {
              n += cot(a, b, c) + cot(b, a, tris[t][(j + 2) % 3]) < 0.0;
            }
          }
        }
      }
    }
  }
  return n;
}

/* problems of every cloned face's triangles against T(f)'s contract */
template <geom::CoordType C> int check_clones(const topo::Complex<C> &k, const topo::TessOverlay<C> &ov)
{
  topo::Skeleton<C> sk(k);
  util::Vector<uint32_t> faces;
  ov.cloned_faces(faces);
  int bad = 0;
  for (const uint32_t f : faces) {
    bad += test::check_tess_tris<C>(k, topo::FaceRef(f), sk, ov.triangles(f));
  }
  return bad;
}

/* ---- the test itself ---- */

void test_predicate()
{
  /* the unit square p(0,0) q(1,1) with r(1,0) and s(0,1): cocircular, so
   * cot a + cot b = 0 and the diagonal stays */
  const double3 p(0, 0, 0), q(1, 1, 0), r(1, 0, 0), s(0, 1, 0);
  UT_CHECK(!topo::delaunay_fails(p, q, r, s));
  /* a rhombus: the long diagonal fails, the short one doesn't */
  const double3 a(-2, 0, 0), b(2, 0, 0), c(0, 1, 0), d(0, -1, 0);
  UT_CHECK(topo::delaunay_fails(a, b, c, d));
  UT_CHECK(!topo::delaunay_fails(c, d, a, b));
  /* symmetric, bit for bit, in its pairs; tilted out of the xy plane */
  const double3 a3(-2, 0, 0.3), b3(2, 0.1, -0.7), c3(0.2, 1, 0.1), d3(0.1, -1, 0.05);
  const bool f = topo::delaunay_fails(a3, b3, c3, d3);
  UT_CHECK(topo::delaunay_fails(b3, a3, c3, d3) == f && topo::delaunay_fails(a3, b3, d3, c3) == f &&
           topo::delaunay_fails(b3, a3, d3, c3) == f);
  /* an angle of pi at r fails; of 0 doesn't */
  UT_CHECK(topo::delaunay_fails(double3(-1, 0, 0), double3(1, 0, 0), double3(0, 0, 0), double3(0, -1, 0)));
  UT_CHECK(!topo::delaunay_fails(double3(-1, 0, 0), double3(1, 0, 0), double3(2, 0, 0), double3(0, -1, 0)));
  /* a corner just inside the circle fails, just outside doesn't */
  const double e = 0x1p-30;
  UT_CHECK(topo::delaunay_fails(p, q, double3(1 - e, e, 0), s));
  UT_CHECK(!topo::delaunay_fails(p, q, double3(1 + e, -e, 0), s));
}

template <geom::CoordType C> void test_f3()
{
  const Coord cc = coord_of<C>();
  for (uint32_t pt = 0; pt < uint32_t(uvcases::find_case("F3")->sweep.size()); pt++) {
    CaseOut o;
    UT_CHECK(generate("F3", pt, o));
    if (!(o.coords & uvcases::coord_bit(cc))) {
      continue;
    }
    Built<C> b(o.mesh, o.frame(cc));
    UT_CHECK(b.ok);
    if (!b.ok) {
      continue;
    }
    /* never writes the base: the cache keeps its pages and bytes */
    const topo::TessCache<C> before = b.tc;
    topo::TessOverlay<C> ov(b.tc);
    UT_CHECK(count_nondelaunay<C>(b.k, ov) == uint32_t(o.nondelaunay));
    const topo::FlipReport rep = ov.flip(b.k, {}, uv::default_flip_options());
    UT_CHECK(rep.code == topo::FlipCode::Ok);
    UT_CHECK(rep.faces_tested == 16 && rep.faces_flipped == 16 && rep.flips == 16 && rep.faces_capped == 0);
    UT_CHECK(rep.nondelaunay == 0 && count_nondelaunay<C>(b.k, ov) == 0);
    UT_CHECK(ov.cloned_count() == 16 && check_clones<C>(b.k, ov) == 0);
    UT_CHECK(b.tc.same_as(before) && ov.base().same_as(before));
    for (uint32_t p = 0; p < b.tc.page_count(); p++) {
      UT_CHECK(b.tc.page_id(p) == before.page_id(p) && ov.base().page_id(p) == before.page_id(p));
    }
    /* a write to a cloned face stays in the overlay */
    const uint32_t f0 = b.rep.face_of[0];
    const std::span<geom::Triangle> w = ov.write(f0);
    UT_CHECK(w.size() == 2);
    std::swap(w[0], w[1]);
    UT_CHECK(b.tc.same_as(before) && ov.base().same_as(before));
    std::swap(w[0], w[1]);
    /* flipping again changes nothing */
    const topo::FlipReport again = ov.flip(b.k, {}, uv::default_flip_options());
    UT_CHECK(again.flips == 0 && again.faces_flipped == 0 && again.nondelaunay == 0 && ov.cloned_count() == 16);
    /* the operator set takes the flipped triangles; the judge set stays T(f) */
    uv::ChartSet cs;
    UT_CHECK(uv::build_chart_set(b.k, "main", {}, cs, {}, &b.tc) == uv::ChartBuildCode::Ok);
    const uv::ChartSet plain = cs;
    UT_CHECK(uv::apply_overlay(ov, cs));
    UT_CHECK(cs.judge.size() == plain.judge.size() && cs.op.size() == cs.judge.size());
    uint32_t differ = 0;
    for (uint32_t t = 0; t < cs.op.size(); t++) {
      differ += memcmp(&cs.op.verts[int(t)], &cs.judge.verts[int(t)], sizeof(cs.op.verts[0])) != 0;
      UT_CHECK(cs.op.face[int(t)] == cs.judge.face[int(t)]);
      UT_CHECK(cs.op.frame[int(t)].x1 > 0.0 && cs.op.frame[int(t)].y2 > 0.0);
      /* winding: the operator triangle's normal agrees with its judge pair's */
      const auto &ov3 = cs.op.verts[int(t)], &jv = cs.judge.verts[int(t)];
      auto normal_z_sign = [&](const std::array<uint32_t, 3> &v) {
        const double3 &a = cs.uv_pos[int(v[0])], &bb = cs.uv_pos[int(v[1])], &c = cs.uv_pos[int(v[2])];
        const double3 u(bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]), x(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
        const double3 n(u[1] * x[2] - u[2] * x[1], u[2] * x[0] - u[0] * x[2], u[0] * x[1] - u[1] * x[0]);
        return n[0] + n[1] + n[2] > 0.0;
      };
      UT_CHECK(normal_z_sign(ov3) == normal_z_sign(jv));
    }
    UT_CHECK(differ == 32);
    UT_CHECK(memcmp(cs.judge.verts.data(), plain.judge.verts.data(), cs.judge.size() * sizeof(cs.judge.verts[0])) ==
             0);
  }
}

template <geom::CoordType C> void test_f4()
{
  const Coord cc = coord_of<C>();
  for (uint32_t pt = 0; pt < uint32_t(uvcases::find_case("F4")->sweep.size()); pt++) {
    CaseOut o;
    UT_CHECK(generate("F4", pt, o));
    if (!(o.coords & uvcases::coord_bit(cc))) {
      continue;
    }
    Built<C> b(o.mesh, o.frame(cc));
    UT_CHECK(b.ok);
    topo::TessOverlay<C> ov(b.tc);
    const topo::FlipReport rep = ov.flip(b.k, {}, uv::default_flip_options());
    UT_CHECK(rep.code == topo::FlipCode::Ok && rep.faces_ok == 8 && rep.faces_projected == 8);
    UT_CHECK(rep.faces_tested == 0 && rep.flips == 0 && ov.cloned_count() == 0);
  }
}

/* face -> its triangles as triples of vertex IDs, each rotated to start at
 * its smallest ID, sorted */
using IdTri = std::array<ident::PersistentId, 3>;
template <geom::CoordType C>
void id_tris(const topo::Complex<C> &k, const topo::TessOverlay<C> &ov, uint32_t f, util::Vector<IdTri> &out)
{
  out.clear();
  const topo::TessFace<C> e = ov.face(f);
  for (const geom::Triangle &t : e.tris) {
    IdTri x;
    for (int i = 0; i < 3; i++) {
      x[size_t(i)] = k.vert_id(k.start_vert(topo::CoedgeRef(e.coedges[t[i]])));
    }
    while (!(x[0] < x[1] && x[0] < x[2])) {
      x = IdTri{x[1], x[2], x[0]};
    }
    out.append(x);
  }
  std::sort(out.data(), out.data() + out.size());
}

/* the loop-head permutation probe on one case point: the same flips, as
 * vertex IDs, face by face; returns the faces compared */
template <geom::CoordType C> uint32_t probe_loop_heads(const CaseOut &o, uint64_t seed, int &bad)
{
  const Coord cc = coord_of<C>();
  const UvTestMesh rot = test::uvprobe::rotated_loop_heads(o.mesh, seed);
  Built<C> a(o.mesh, o.frame(cc)), b(rot, o.frame(cc));
  if (!a.ok || !b.ok) {
    bad++;
    return 0;
  }
  topo::TessOverlay<C> oa(a.tc), ob(b.tc);
  const topo::FlipReport ra = oa.flip(a.k, {}, uv::default_flip_options());
  const topo::FlipReport rb = ob.flip(b.k, {}, uv::default_flip_options());
  bad += ra.flips != rb.flips || ra.faces_flipped != rb.faces_flipped || ra.nondelaunay != rb.nondelaunay;
  util::Vector<IdTri> ta, tb;
  uint32_t n = 0;
  for (uint32_t p = 0; p < uint32_t(o.mesh.polygons.size()); p++) {
    const uint32_t fa = a.rep.face_of[int(p)], fb = b.rep.face_of[int(p)];
    if (oa.status(fa) != topo::TessFaceStatus::Ok) {
      continue;
    }
    bad += oa.cloned(fa) != ob.cloned(fb);
    id_tris<C>(a.k, oa, fa, ta);
    id_tris<C>(b.k, ob, fb, tb);
    if (ta.size() != tb.size() || memcmp(ta.data(), tb.data(), ta.size() * sizeof(IdTri)) != 0) {
      bad++;
      fprintf(stderr, "loop heads: polygon %u's triangles differ (seed %llu)\n", p, (unsigned long long)seed);
    }
    n++;
  }
  return n;
}

template <geom::CoordType C> void test_loop_heads_f3()
{
  const Coord cc = coord_of<C>();
  for (uint32_t pt = 0; pt < uint32_t(uvcases::find_case("F3")->sweep.size()); pt++) {
    CaseOut o;
    UT_CHECK(generate("F3", pt, o));
    if (!(o.coords & uvcases::coord_bit(cc))) {
      continue;
    }
    for (const uint64_t seed : {1ull, 2ull, 3ull}) {
      int bad = 0;
      UT_CHECK(probe_loop_heads<C>(o, seed, bad) == 16);
      UT_CHECK(bad == 0);
    }
  }
}

template <geom::CoordType C> void test_threads_and_stale()
{
  CaseOut o;
  UT_CHECK(generate("F3", 0, o));
  /* a planar convex 64-gon whose corners are cocircular in its projection
   * along z (unevenly spaced), on the plane z = x: T(f)'s CDT breaks the
   * projection's ties its own way, and in 3-D the corners lie on an ellipse
   * stretched along x, whose Delaunay triangulation is far from it */
  UvTestMesh m;
  const uint32_t n = 64;
  util::Vector<uint32_t, 64> loop;
  for (uint32_t i = 0; i < n; i++) {
    double s3, c3, s, c;
    const double t = 2.0 * std::numbers::pi * double(i) / double(n);
    litestl::math::detmath::sincos(3.0 * t, &s3, &c3);
    litestl::math::detmath::sincos(t + 0.2 * s3, &s, &c);
    loop.append(m.vertex(c, s, c));
  }
  const uint32_t sizes[1] = {n};
  m.polygon(std::span<const uint32_t>(loop.data(), loop.size()), std::span<const uint32_t>(sizes, 1));
  m.layout("main");
  const Coord cc = coord_of<C>();
  geom::TileFrame frame;
  Built<C> b(m, frame);
  UT_CHECK(b.ok);
  if (!b.ok) {
    return;
  }
  topo::TessOverlay<C> one(b.tc);
  topo::FlipReport r1;
  {
    litestl::task::ScopedBandCount sc(1);
    r1 = one.flip(b.k, {}, uv::default_flip_options());
  }
  UT_CHECK(check_clones<C>(b.k, one) == 0);
  for (const int bands : {2, 8}) {
    litestl::task::ScopedBandCount sc(bands);
    topo::TessOverlay<C> other(b.tc);
    const topo::FlipReport r = other.flip(b.k, {}, uv::default_flip_options());
    UT_CHECK(other.same_as(one) && r.flips == r1.flips && r.nondelaunay == r1.nondelaunay);
  }
  printf("%s 64-gon on an ellipse: %llu flips over %llu interior edges, %u still failing\n", uvcases::coord_name(cc),
         (unsigned long long)r1.flips, (unsigned long long)r1.interior_edges, r1.nondelaunay);
  /* the loop-head probe where the flips depend on each other */
  {
    CaseOut gon;
    gon.mesh = m;
    for (const uint64_t seed : {1ull, 2ull, 3ull, 4ull}) {
      int bad = 0;
      UT_CHECK(probe_loop_heads<C>(gon, seed, bad) == 1 && bad == 0);
    }
  }
  /* a cap of 0 flips nothing and reports the face capped, if it needed a
   * flip; a cap of 1 flip per edge keeps a valid partial result */
  for (const int32_t cap : {0, 1}) {
    topo::FlipOptions fo;
    fo.flips_per_edge = cap;
    topo::TessOverlay<C> capped(b.tc);
    const topo::FlipReport r = capped.flip(b.k, {}, fo);
    UT_CHECK(check_clones<C>(b.k, capped) == 0);
    if (cap == 0) {
      UT_CHECK(r.flips == 0 && capped.cloned_count() == 0 && r.faces_capped == (r1.flips ? 1u : 0u));
    }
    else {
      UT_CHECK(r.flips <= r.interior_edges && (r.faces_capped == 0 || r.flips == r.interior_edges));
      /* the 64-gon needs about 3 flips per edge, so a cap of 1 binds */
      UT_CHECK(r1.flips > r1.interior_edges && r.faces_capped == 1 && r.flips == r.interior_edges);
    }
  }
  /* a stale base: the overlay of another complex's cache does nothing */
  Built<C> other(o.mesh, o.frame(cc));
  if (other.ok) {
    topo::TessOverlay<C> st(other.tc);
    UT_CHECK(st.flip(b.k).code == topo::FlipCode::Stale && st.cloned_count() == 0);
  }
}

/* ---- every case: tiling, the probe and the cap ---- */

struct Stats {
  uint32_t runs = 0, faces_ok = 0, faces_projected = 0, faces_tested = 0, faces_flipped = 0, faces_capped = 0;
  uint32_t nondelaunay = 0, faces_failing = 0, probed = 0;
  uint64_t flips = 0, interior = 0;
  double max_ratio = 0.0; /* flips / interior edges, worst face */
  util::string worst;
};

template <geom::CoordType C> void sweep_one(const CaseRun &run, const CaseOut &o, Stats &st, bool probe)
{
  const Coord cc = coord_of<C>();
  Built<C> b(o.mesh, o.frame(cc));
  UT_CHECK(b.ok);
  if (!b.ok) {
    return;
  }
  topo::TessOverlay<C> ov(b.tc);
  const topo::FlipReport r = ov.flip(b.k, {}, uv::default_flip_options());
  st.runs++;
  st.faces_ok += r.faces_ok;
  st.faces_projected += r.faces_projected;
  st.faces_tested += r.faces_tested;
  st.faces_flipped += r.faces_flipped;
  st.faces_capped += r.faces_capped;
  st.flips += r.flips;
  st.interior += r.interior_edges;
  st.nondelaunay += r.nondelaunay;
  for (const topo::FaceFlips &ff : r.faces) {
    st.faces_failing += ff.nondelaunay != 0;
    const double ratio = double(ff.flips) / double(ff.interior_edges);
    if (ratio > st.max_ratio) {
      st.max_ratio = ratio;
      st.worst = uvcases::label(run);
      st.worst += " ";
      st.worst += uvcases::coord_name(cc);
    }
  }
  const int bad = check_clones<C>(b.k, ov);
  UT_CHECK(bad == 0);
  if (bad) {
    fprintf(stderr, "%s %s: %d tiling problems after flips\n", uvcases::label(run).c_str(), uvcases::coord_name(cc),
            bad);
  }
  UT_CHECK(b.tc.same_as(ov.base()));
  if (probe) {
    int pbad = 0;
    st.probed += probe_loop_heads<C>(o, 7, pbad) != 0;
    UT_CHECK(pbad == 0);
    if (pbad) {
      fprintf(stderr, "%s %s: loop-head probe differs\n", uvcases::label(run).c_str(), uvcases::coord_name(cc));
    }
  }
}

void sweep(uvcases::Sweep which, uvcases::Sample sample)
{
  Stats st;
  for (const CaseRun &run : uvcases::enumerate(which)) {
    CaseOut o;
    if (!uvcases::generate(run, o)) {
      continue;
    }
    /* the probe in double on every point (the heavy ones excluded) */
    const bool probe = which == uvcases::Sweep::Default;
    if ((o.coords & uvcases::kDouble) && sample.take(run)) {
      sweep_one<double>(run, o, st, probe);
    }
    if ((o.coords & uvcases::kFloat) && sample.take(run)) {
      sweep_one<float>(run, o, st, false);
    }
    if ((o.coords & uvcases::kLattice) && sample.take(run)) {
      sweep_one<geom::Lattice>(run, o, st, false);
    }
  }
  printf("flip sweep (%s): %u runs, %u Ok faces (%u projected), %u tested, %u flipped, %llu flips over %llu "
         "interior edges; cap bound on %u faces; %u edges on %u faces still failing; worst face %.3f flips per "
         "interior edge (%s); loop-head probe on %u runs\n",
         which == uvcases::Sweep::Default ? "default" : "heavy", st.runs, st.faces_ok, st.faces_projected,
         st.faces_tested, st.faces_flipped, (unsigned long long)st.flips, (unsigned long long)st.interior,
         st.faces_capped, st.nondelaunay, st.faces_failing, st.max_ratio, st.worst.c_str(), st.probed);
}

template <geom::CoordType C> void run()
{
  test_f3<C>();
  test_f4<C>();
  test_loop_heads_f3<C>();
  test_threads_and_stale<C>();
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  bool heavy = false;
  for (int i = 1; i < argc; i++) {
    heavy |= std::string_view(argv[i]) == "--long";
  }
  if (heavy) {
    sweep(uvcases::Sweep::Heavy, uvcases::Sample(argc, argv));
    return ut_test_end();
  }
  test_predicate();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  sweep(uvcases::Sweep::Default, uvcases::Sample(argc, argv));
  return ut_test_end();
}
