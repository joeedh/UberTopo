/* The pathological case suite (plan 2026-12-02-uv-generation §7, W5): the
 * registry (tests/gen/uv_cases/) and the W5 check of every case.
 *
 * For every (case, point, seed) and every coordinate type the point applies
 * to:
 *  (a) the builder accepts the mesh (§7.1);
 *  (b) the faces with no T(f) are exactly the case's NoTess faces, with
 *      their reasons, and every other face is Ok;
 *  (c) each ChartExpect holds on a ChartSet of the built complex, and the
 *      ChartSet passes check_chart_set's invariants;
 *  (d) generation is deterministic: generating again gives the same bytes,
 *      and each case's hash over its default sweep matches its golden (so
 *      the bytes are the same on every platform, P1). Generation runs on one
 *      thread, so there is no thread count to vary.
 * Also: the registry holds every id of §7.2's catalogue once, in its group,
 * and every case's metadata is complete.
 *
 * Usage: test_uv_cases [--long] [--case=ID] [--print-goldens] [--list]
 *  --long runs only the heavy points (ctest test_uv_cases_long, label long);
 *  --case=ID runs one case; --print-goldens prints the golden table;
 *  --list prints every case and run with its metadata and expectations.
 * The summary also prints the distributions of corners per polygon and per
 * position over the sweep (§4.9 wants inline sizes from measurements). */

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_chart_check.h"
#include "support/uv_sample.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvcases;
namespace util = litestl::util;
using litestl::math::double3;
using test::UvBuildReport;
using test::UvTestMesh;

namespace {

/* ---- goldens: each case's mesh hash over its default sweep ----
 * Regenerate with --print-goldens after a deliberate change to a generator. */
struct Golden {
  const char *id;
  uint64_t hash;
};
// clang-format off
const Golden kGoldens[] = {
    {"G1", 0xa6b56fa29ac5f695ull},
    {"G2", 0xb6ff3f04bb54068aull},
    {"G3", 0x780b01fd5fa7ff79ull},
    {"G4", 0xd005c4ffa3572b8full},
    {"G5", 0x21227a5de4c76b1bull},
    {"G6", 0x6203478d742df90cull},
    {"N1", 0xdf5d415f894d02d5ull},
    {"N2", 0x5492c399a192809bull},
    {"N3", 0x935e9d912f2a7e8cull},
    {"N4", 0x768062487322e470ull},
    {"T1", 0xd550d7f3a6c7bf4bull},
    {"T2", 0x4d42e58941ffa1ffull},
    {"T3", 0x1a40843e46f25aa4ull},
    {"T4", 0x2595ba84f7ffd58eull},
    {"T5", 0xb0b3ad5611b93d89ull},
    {"T6", 0x4fa8634a7f167406ull},
    {"T7", 0x68d770c52421e81cull},
    {"T8", 0xec5b1efed289ac5aull},
    {"T9", 0xefb60cc1dcac1c20ull},
    {"T10", 0x31042b05c6cb4e9full},
    {"T11", 0x9e6c5ecd3f7ca34bull},
    {"T12", 0xcf6de12f0b890b01ull},
    {"F1", 0x227014e0b005c2bcull},
    {"F2", 0xb71d4f374b6a09b3ull},
    {"F3", 0xa7b4e9cf1e2e182full},
    {"F4", 0x086a89e5462f6310ull},
    {"F5", 0xc8f8d1bb65f6eaafull},
    {"F6", 0x67dbd781fc0cecbdull},
    {"S1", 0xbec49c0b82fbd2d5ull},
    {"S2", 0x11a29583f90427ecull},
    {"S3", 0xe3d0cb268af87a06ull},
    {"S4", 0x74c27cfb15430657ull},
    {"S5", 0x69fc078ef8f558b4ull},
    {"D1", 0x9426c38e73c13eb4ull},
    {"D2", 0x10ddca3976ad356dull},
    {"D3", 0x7a641b2e252da49aull},
    {"D4", 0x0fdb91083b77616full},
    {"D5", 0x265470b5235df80cull},
    {"D6", 0xfcd608bcae58dd75ull},
    {"P1", 0x8230aae18a76b02full},
    {"P2", 0xfedbd757799b9d16ull},
    {"P3", 0x0179a3f2143b8b92ull},
    {"P4", 0xef72401536d38905ull},
    {"P5", 0x83a51b7f3eb414acull},
    {"P6", 0x12a30d54cf6f0a53ull},
    {"P7", 0xf02b51c7850f0695ull},
    {"P8", 0xa6e5b6852d306951ull},
    {"C1", 0x9470d034b706323bull},
    {"C2", 0x49dc9025eed4458cull},
    {"C3", 0x5bf165eab82fc69eull},
    {"C4", 0xfc9c5e0ac13d7601ull},
    {"C5", 0x5b10dfa827c1fe68ull},
    {"C6", 0x5f6524eec950a932ull},
    {"K1", 0x2f5f20ea511b3f6eull},
    {"K2", 0xe5e178feb69c7498ull},
    {"K3", 0x4ff0d5c5ebd94c4eull},
    {"K4", 0x047bf5b48dfeab5eull},
    {"K5", 0xfdd899769ede389dull},
    {"K6", 0xc1a1c3a4596ebbfcull},
    {"K7", 0x24bdbae171ed00c0ull},
    {"Z1", 0xe0a0d7600b9571e8ull},
    {"Z2", 0x7399d349f787d28eull},
};
// clang-format on

/* ---- the registry ---- */

const char *const kCatalogue[] = {
    "G1", "G2", "G3", "G4", "G5", "G6",                                     /* */
    "N1", "N2", "N3", "N4",                                                 /* */
    "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8", "T9", "T10", "T11", "T12", /* */
    "F1", "F2", "F3", "F4", "F5", "F6",                                     /* */
    "S1", "S2", "S3", "S4", "S5",                                           /* */
    "D1", "D2", "D3", "D4", "D5", "D6",                                     /* */
    "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8",                         /* */
    "C1", "C2", "C3", "C4", "C5", "C6",                                     /* */
    "K1", "K2", "K3", "K4", "K5", "K6", "K7",                               /* */
    "Z1", "Z2",
};

void test_registry()
{
  const auto cases = all_cases();
  UT_CHECK(cases.size() == sizeof(kCatalogue) / sizeof(kCatalogue[0]));
  for (uint32_t i = 0; i < uint32_t(cases.size()) && i < sizeof(kCatalogue) / sizeof(kCatalogue[0]); i++) {
    const CaseDef &d = cases[i];
    /* catalogue order, each id once, its group its first letter */
    UT_CHECK(std::string_view(d.id) == kCatalogue[i]);
    UT_CHECK(group_name(d.group)[0] == d.id[0]);
    UT_CHECK(find_case(d.id) == &d);
    UT_CHECK(d.title && d.title[0]);
    UT_CHECK(d.sweep.size() > 0);
    UT_CHECK((d.coords & kDouble) != 0); /* §7.1: every case builds in double */
    UT_CHECK(d.gen != nullptr || d.status == Status::Deferred);
    UT_CHECK(d.status == Status::Built || (d.status_note && d.status_note[0]));
    UT_CHECK(d.blender == Blender::Applies || (d.blender_note && d.blender_note[0]));
    /* parameters: named ones first; unnamed ones zero at every point */
    const uint32_t np = d.param_count();
    for (uint32_t k = np; k < uint32_t(kMaxParams); k++) {
      UT_CHECK(d.params[k] == nullptr);
      for (const Point &p : d.sweep) {
        UT_CHECK(p.v[k] == 0.0);
      }
    }
    /* points are distinct */
    for (uint32_t a = 0; a < uint32_t(d.sweep.size()); a++) {
      for (uint32_t b = a + 1; b < uint32_t(d.sweep.size()); b++) {
        UT_CHECK(memcmp(d.sweep[a].v, d.sweep[b].v, sizeof(d.sweep[a].v)) != 0);
      }
    }
  }
  UT_CHECK(find_case("X9") == nullptr);
  const auto all = enumerate(Sweep::All), def = enumerate(Sweep::Default), heavy = enumerate(Sweep::Heavy);
  UT_CHECK(all.size() == def.size() + heavy.size());
  UT_CHECK(def.size() > 0 && heavy.size() > 0);
}

/* ---- checks of one built case ---- */

/* what the checks covered, for the summary */
struct Counts {
  uint64_t builds = 0, notess = 0, chart_sets = 0, charts = 0, excluded = 0, delaunay = 0;
};
Counts &counts()
{
  static Counts c;
  return c;
}

struct Fail {
  const util::string &label;
  const char *coord;
  uint32_t n = 0;
  void operator()(const char *what, long long a = 0, long long b = 0)
  {
    ubertopo::test::failures()++;
    if (n++ < 6) {
      fprintf(stderr, "%s [%s]: %s (%lld, %lld)\n", label.c_str(), coord, what, a, b);
    }
  }
};

template <geom::CoordType C> double3 local_d(const geom::Point<C> &p, const geom::TileFrame &frame)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return frame.to_local(p);
  }
  else {
    return double3(double(p[0]), double(p[1]), double(p[2]));
  }
}

/* interior T(f) edges of the Ok faces that fail the 3-D Delaunay test */
template <geom::CoordType C>
uint32_t count_nondelaunay(const topo::Complex<C> &k, const topo::TessCache<C> &tc, const geom::TileFrame &frame)
{
  uint32_t n = 0;
  k.faces.for_each_live([&](uint32_t f) {
    if (tc.status(f) != topo::TessFaceStatus::Ok) {
      return;
    }
    const auto face = tc.face(f);
    const auto &tris = face.tris;
    auto cot = [&](uint32_t a, uint32_t b, uint32_t c) { /* at c, opposite a-b */
      const double3 pa = local_d<C>(face.pts[a], frame), pb = local_d<C>(face.pts[b], frame),
                    pc = local_d<C>(face.pts[c], frame);
      const double3 u(pa[0] - pc[0], pa[1] - pc[1], pa[2] - pc[2]), v(pb[0] - pc[0], pb[1] - pc[1], pb[2] - pc[2]);
      const double dot = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
      const double cx = u[1] * v[2] - u[2] * v[1], cy = u[2] * v[0] - u[0] * v[2], cz = u[0] * v[1] - u[1] * v[0];
      return dot / std::sqrt(cx * cx + cy * cy + cz * cz);
    };
    for (uint32_t s = 0; s < uint32_t(tris.size()); s++) {
      for (uint32_t t = s + 1; t < uint32_t(tris.size()); t++) {
        for (int i = 0; i < 3; i++) {
          const uint32_t a = tris[s][i], b = tris[s][(i + 1) % 3], c = tris[s][(i + 2) % 3];
          for (int j = 0; j < 3; j++) {
            if (tris[t][j] == b && tris[t][(j + 1) % 3] == a) {
              const uint32_t d = tris[t][(j + 2) % 3];
              n += cot(a, b, c) + cot(b, a, d) < 0.0;
            }
          }
        }
      }
    }
  });
  return n;
}

const char *excl_name(uv::ExcludeCode c)
{
  return uv::exclude_code_name(c);
}

template <geom::CoordType C>
void check_charts(const CaseOut &o, const topo::Complex<C> &k, const topo::TessCache<C> &tc, const UvBuildReport &rep,
                  Fail &fail)
{
  for (const ChartExpect &e : o.charts) {
    const std::string_view name(o.mesh.layouts[int(e.layout)].name);
    uv::ChartSet cs;
    if (uv::build_chart_set(k, name, e.opt, cs, {}, &tc) != uv::ChartBuildCode::Ok) {
      fail("build_chart_set failed");
      continue;
    }
    /* check_chart_set walks every loop edge over the chart's edges:
     * quadratic, so only on charts of moderate size */
    if (cs.judge.size() <= 20000) {
      const uint32_t bad = test::uvc::check_chart_set(k, tc, cs);
      if (bad) {
        fail("check_chart_set", bad);
      }
    }
    if (e.charts >= 0 && int32_t(cs.chart_count()) != e.charts) {
      fail("chart count", cs.chart_count(), e.charts);
    }
    if (e.forced_seams >= 0 && int32_t(cs.forced_seams.size()) != e.forced_seams) {
      fail("forced seams", cs.forced_seams.size(), e.forced_seams);
    }
    if (e.uv_issues >= 0 && int32_t(cs.uv_issues.size()) != e.uv_issues) {
      fail("uv issues", cs.uv_issues.size(), e.uv_issues);
    }
    /* excluded faces, exactly */
    util::Vector<uv::ExcludedFace> want;
    for (const ExcludeExpect &x : e.excluded) {
      uv::ExcludedFace f;
      f.face = rep.face_of[int(x.poly)];
      f.code = x.code;
      want.append(f);
    }
    for (const NoTessFace &x : o.notess) {
      uv::ExcludedFace f;
      f.face = rep.face_of[int(x.poly)];
      f.code = uv::ExcludeCode::NoTess;
      f.reason = x.reason;
      want.append(f);
    }
    want.sort([](const uv::ExcludedFace &a, const uv::ExcludedFace &b) {
      return a.face < b.face ? -1 : a.face > b.face ? 1 : 0;
    });
    counts().excluded += want.size();
    if (want.size() != cs.excluded.size()) {
      fail("excluded count", cs.excluded.size(), want.size());
    }
    else {
      for (int i = 0; i < want.size(); i++) {
        const uv::ExcludedFace &a = cs.excluded[i], &b = want[i];
        if (a.face != b.face || a.code != b.code || (a.code == uv::ExcludeCode::NoTess && a.reason != b.reason)) {
          fail(excl_name(a.code), a.face, b.face);
        }
      }
    }
    /* anchored charts, then every other chart */
    util::Vector<uint8_t> named;
    named.resize(cs.chart_count());
    for (int i = 0; i < named.size(); i++) {
      named[i] = 0;
    }
    counts().chart_sets++;
    auto check_topo = [&](uint32_t c, const ChartTopo &t, bool pins) {
      counts().charts++;
      const uv::ChartInfo &info = cs.info[int(c)];
      if (info.cls != t.cls || info.chi != t.chi || info.b != t.b || info.g != t.g || info.irregular != 0) {
        fprintf(stderr, "  chart %u: %s chi %d b %u g %d irregular %u; want %s chi %d b %u g %d\n", c,
                uv::chart_class_name(info.cls), info.chi, info.b, info.g, info.irregular, uv::chart_class_name(t.cls),
                t.chi, t.b, t.g);
        fail("chart topology", c);
      }
      if (pins && ((t.pins_hard >= 0 && int32_t(info.pins_hard) != t.pins_hard) ||
                   (t.pins_soft >= 0 && int32_t(info.pins_soft) != t.pins_soft) ||
                   (t.pins_ignored >= 0 && int32_t(info.pins_ignored) != t.pins_ignored)))
      {
        fprintf(stderr, "  chart %u: pins %u/%u/%u; want %d/%d/%d\n", c, info.pins_hard, info.pins_soft,
                info.pins_ignored, t.pins_hard, t.pins_soft, t.pins_ignored);
        fail("chart pins", c);
      }
    };
    for (const ChartTopo &t : e.topo) {
      const uint32_t f = rep.face_of[int(t.poly)];
      const uint32_t c = cs.chart_of_face[int(f)];
      if (c == topo::NONE) {
        fail("anchor polygon in no chart", t.poly);
        continue;
      }
      named[int(c)] = 1;
      check_topo(c, t, true);
    }
    if (e.every_set) {
      for (uint32_t c = 0; c < cs.chart_count(); c++) {
        if (!named[int(c)]) {
          check_topo(c, e.every, true);
        }
      }
    }
  }
}

template <geom::CoordType C> void check_build(const util::string &label, const CaseOut &o, Coord coord)
{
  Fail fail{label, coord_name(coord)};
  const geom::TileFrame frame = o.frame(coord);
  topo::Complex<C> k;
  UvBuildReport rep;
  const bool ok = test::build_complex<C>(o.mesh, k, rep, frame);
  /* (a) */
  if (ok != o.builds) {
    fail(ok ? "built, but the case says the builder refuses it" : "build_complex failed");
    for (int i = 0; i < rep.issues.size() && i < 4; i++) {
      fprintf(stderr, "  mesh issue %d at %u\n", int(rep.issues[i].code), rep.issues[i].index);
    }
    for (int i = 0; i < rep.build.issues.size() && i < 4; i++) {
      fprintf(stderr, "  builder: %s key %u\n", topo::build_code_name(rep.build.issues[i].code),
              rep.build.issues[i].key);
    }
    return;
  }
  if (!ok) {
    return;
  }
  /* (b) */
  counts().builds++;
  counts().notess += o.notess.size();
  topo::TessCache<C> tc;
  tc.build(k);
  util::Vector<topo::TessStatus> want;
  util::Vector<uint8_t> notess;
  notess.resize(o.mesh.polygons.size());
  want.resize(o.mesh.polygons.size());
  for (int i = 0; i < notess.size(); i++) {
    notess[i] = 0;
  }
  for (const NoTessFace &x : o.notess) {
    notess[int(x.poly)] = 1;
    want[int(x.poly)] = x.reason;
  }
  for (uint32_t p = 0; p < uint32_t(o.mesh.polygons.size()); p++) {
    const uint32_t f = rep.face_of[int(p)];
    const topo::TessFaceStatus st = tc.status(f);
    if (notess[int(p)]) {
      if (st != topo::TessFaceStatus::NoTess || tc.reason(f) != want[int(p)]) {
        fail("expected NoTess", p, int(st));
      }
    }
    else if (st != topo::TessFaceStatus::Ok) {
      fail("face not Ok", p, int(st) * 16 + int(tc.reason(f)));
    }
  }
  /* (c) */
  check_charts(o, k, tc, rep, fail);
  if (o.nondelaunay >= 0) {
    const uint32_t n = count_nondelaunay(k, tc, frame);
    counts().delaunay++;
    if (int32_t(n) != o.nondelaunay) {
      fail("non-Delaunay interior edges", n, o.nondelaunay);
    }
  }
}

/* ---- the sweep ---- */

/* A histogram of small counts, for the inline sizes §4.9 wants measured:
 * corners per polygon and corners per position (the fan at a vertex). */
struct Histogram {
  static constexpr uint32_t kCap = 1024; /* larger values count in the last bin */
  util::Vector<uint64_t> bins;
  uint64_t total = 0;
  void add(uint32_t v)
  {
    if (bins.size() == 0) {
      bins.resize(kCap + 1);
      for (int i = 0; i < bins.size(); i++) {
        bins[i] = 0;
      }
    }
    bins[int(v < kCap ? v : kCap)]++;
    total++;
  }
  uint32_t quantile(double q) const
  {
    uint64_t acc = 0;
    for (int i = 0; i < bins.size(); i++) {
      acc += bins[i];
      if (double(acc) >= q * double(total)) {
        return uint32_t(i);
      }
    }
    return 0;
  }
  void print(const char *what) const
  {
    uint32_t max = 0;
    for (int i = 0; i < bins.size(); i++) {
      max = bins[i] ? uint32_t(i) : max;
    }
    printf("%s: p50 %u, p90 %u, p99 %u, p99.9 %u, max %u%s (%llu)\n", what, quantile(0.5), quantile(0.9),
           quantile(0.99), quantile(0.999), max, max == kCap ? "+" : "", (unsigned long long)total);
  }
};

void measure(const UvTestMesh &m, Histogram &corners, Histogram &fans)
{
  util::Vector<uint32_t> fan;
  fan.resize(m.positions.size());
  for (int i = 0; i < fan.size(); i++) {
    fan[i] = 0;
  }
  for (const uint32_t v : m.corner_vert) {
    fan[int(v)]++;
  }
  for (const uint32_t n : fan) {
    if (n) {
      fans.add(n);
    }
  }
  for (const test::UvTestPolygon &p : m.polygons) {
    corners.add(m.loop_start[int(p.first_loop + p.loop_count)] - m.loop_start[int(p.first_loop)]);
  }
}

struct CaseStats {
  const CaseDef *def = nullptr;
  uint32_t runs = 0, builds = 0;
  double seconds = 0.0;
  uint64_t hash = 0xcbf29ce484222325ull;
  uint64_t polys = 0;
};

void run_sweep(Sweep sweep, std::string_view only, bool print_goldens, Sample sample)
{
  const auto runs = enumerate(sweep);
  util::Vector<CaseStats> stats;
  util::Vector<uint8_t> a, b;
  Histogram corners, fans;
  for (const CaseRun &run : runs) {
    if ((!only.empty() && only != run.def->id) || !sample.take(run)) {
      continue;
    }
    if (stats.size() == 0 || stats.last().def != run.def) {
      CaseStats s;
      s.def = run.def;
      stats.append(s);
    }
    CaseStats &st = stats.last();
    const util::string lab = label(run);
    const auto t0 = std::chrono::steady_clock::now();
    CaseOut o, o2;
    UT_CHECK(generate(run, o));
    UT_CHECK(generate(run, o2));
    /* (d) */
    mesh_bytes(o.mesh, a);
    mesh_bytes(o2.mesh, b);
    if (a.size() != b.size() || memcmp(a.data(), b.data(), a.size()) != 0) {
      fprintf(stderr, "%s: generated twice, different bytes\n", lab.c_str());
      ubertopo::test::failures()++;
    }
    const uint64_t h = mesh_hash(o.mesh);
    for (int i = 0; i < 8; i++) {
      st.hash = (st.hash ^ ((h >> (8 * i)) & 0xff)) * 0x100000001b3ull;
    }
    /* the point narrows the case's types, never widens them */
    UT_CHECK((o.coords & ~run.def->coords) == 0);
    UT_CHECK((o.coords & kDouble) != 0);
    UT_CHECK(o.mesh.layouts.size() > 0);
    if (o.note) {
      fprintf(stderr, "%s: note: %s\n", lab.c_str(), o.note);
    }
    if (o.coords & kDouble) {
      check_build<double>(lab, o, Coord::Double);
      st.builds++;
    }
    if (o.coords & kFloat) {
      check_build<float>(lab, o, Coord::Float);
      st.builds++;
    }
    if (o.coords & kLattice) {
      check_build<geom::Lattice>(lab, o, Coord::Lattice);
      st.builds++;
    }
    st.runs++;
    st.polys += o.mesh.polygons.size();
    measure(o.mesh, corners, fans);
    st.seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  }
  printf("%-4s %-8s %5s %6s %10s %9s\n", "case", "status", "runs", "builds", "polygons", "seconds");
  double total = 0.0;
  for (const CaseStats &s : stats) {
    printf("%-4s %-8s %5u %6u %10llu %9.3f\n", s.def->id, status_name(s.def->status), s.runs, s.builds,
           (unsigned long long)s.polys, s.seconds);
    total += s.seconds;
  }
  printf("total %.3f s\n", total);
  const Counts &n = counts();
  printf("checked: %llu builds, %llu NoTess faces, %llu chart sets, %llu charts' topology, %llu excluded faces, "
         "%llu Delaunay counts\n",
         (unsigned long long)n.builds, (unsigned long long)n.notess, (unsigned long long)n.chart_sets,
         (unsigned long long)n.charts, (unsigned long long)n.excluded, (unsigned long long)n.delaunay);
  corners.print("corners per polygon");
  fans.print("corners per position");
  if (sweep != Sweep::Default) {
    return;
  }
  if (print_goldens) {
    for (const CaseStats &s : stats) {
      printf("    {\"%s\", 0x%016llxull},\n", s.def->id, (unsigned long long)s.hash);
    }
  }
  for (const CaseStats &s : stats) {
    const Golden *g = nullptr;
    for (const Golden &x : kGoldens) {
      if (std::string_view(x.id) == s.def->id) {
        g = &x;
      }
    }
    if (!g || g->hash != s.hash) {
      fprintf(stderr, "%s: mesh hash 0x%016llx, golden %s\n", s.def->id, (unsigned long long)s.hash,
              g ? "differs" : "missing");
      ubertopo::test::failures()++;
    }
  }
}

/* --list: every case and run with its metadata and what it expects */
void print_list()
{
  for (const CaseDef &d : all_cases()) {
    printf("%s [%s] %s%s%s\n", d.id, status_name(d.status), d.title, d.status_note ? " -- " : "",
           d.status_note ? d.status_note : "");
  }
  for (const CaseRun &run : enumerate(Sweep::All)) {
    CaseOut o;
    generate(run, o);
    char types[4] = {o.coords & kDouble ? 'D' : '-', o.coords & kFloat ? 'F' : '-', o.coords & kLattice ? 'L' : '-',
                     0};
    printf("%-34s %s %s%s polys %u notess %u", label(run).c_str(), types,
           run.def->sweep[run.point].heavy ? "long " : "", o.blender == Blender::Applies ? "blender" : "blender-n/a",
           uint32_t(o.mesh.polygons.size()), uint32_t(o.notess.size()));
    for (const ChartExpect &e : o.charts) {
      printf(" | %s%s: %d charts", e.opt.mode == uv::ChartMode::Seams ? "seams" : "islands",
             e.opt.include_apertures ? "+ap" : "", e.charts);
      for (const ChartTopo &t : e.topo) {
        printf(" [%s %d/%u/%d", uv::chart_class_name(t.cls), t.chi, t.b, t.g);
        if (t.pins_hard >= 0 || t.pins_soft >= 0 || t.pins_ignored >= 0) {
          printf(" pins %d/%d/%d", t.pins_hard, t.pins_soft, t.pins_ignored);
        }
        printf("]");
      }
      if (e.every_set) {
        printf(" rest [%s %d/%u/%d]", uv::chart_class_name(e.every.cls), e.every.chi, e.every.b, e.every.g);
      }
      if (e.forced_seams >= 0) {
        printf(" forced %d", e.forced_seams);
      }
      if (e.uv_issues >= 0) {
        printf(" uv-issues %d", e.uv_issues);
      }
      if (e.excluded.size()) {
        printf(" excluded %d", int(e.excluded.size()));
      }
    }
    if (o.nondelaunay >= 0) {
      printf(" | non-Delaunay %d", o.nondelaunay);
    }
    printf("\n");
  }
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  bool heavy = false, print_goldens = false;
  std::string_view only;
  for (int i = 1; i < argc; i++) {
    const std::string_view arg(argv[i]);
    if (arg == "--long") {
      heavy = true;
    }
    else if (arg == "--print-goldens") {
      print_goldens = true;
    }
    else if (arg.substr(0, 7) == "--case=") {
      only = arg.substr(7);
    }
    else if (arg == "--list") {
      print_list();
      return 0;
    }
  }
  test_registry();
  run_sweep(heavy ? Sweep::Heavy : Sweep::Default, only, print_goldens, Sample(argc, argv));
  return ut_test_end();
}
