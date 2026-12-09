/* §5.3's invariance probes and the sensitivity probe (plan
 * 2026-12-03-uv-phase3 W18; docs/plans/2026-12-08-uv-w18-probes.md), measure
 * only: the owner's narrowed scope (2026-12-06) is that no difference fails
 * the test. It fails only on a broken harness: a reference that builds while
 * its probe doesn't, or a crash.
 *
 * Part 1, the table's ProbeDiff entries (N1 and N2 against N2-p3, F3 p3 and
 * p4 against F3 p1): for every family the entries name (the five single
 * stages and the pipeline) and every coordinate type the point applies to,
 * the probe is compared with its reference (uv_probe_diff.h) and the entry
 * evaluated with EvalInput::probe. A Fail is printed as "over the bound" and
 * counted, not gated.
 *
 * Part 2, the probes on case points (the pipeline in Seams mode; C4 in Auto
 * mode too): scales by 2^-20 and 2^20 and three axis maps (double, float),
 * a representable translation (double), loop heads, positions and polygons
 * with IDs kept (all types), positions and polygons with IDs renumbered (no
 * claim), and a jitter of 2^-20 L (double; no claim). Printed: a matrix of
 * case x probe (the worst aligned difference as a power of two, "=" if every
 * run was bit-identical, and letters for what changed), every candidate run,
 * and a summary per probe.
 *
 * Usage: test_uv_probes [--all] [-v] [--case ID]
 *  - --all: every case of the default sweep (default: kShortCases); a
 *    manual run, not a ctest (W20, P5: it measures only, and
 *    test_uv_api_long runs the same cases end to end);
 *  - -v: one line per run. */

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <cstdlib>
#include <string>
#include <string_view>

#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "support/uv_probe.h"
#include "support/uv_probe_diff.h"
#include "support/uv_seam_report.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/tutte.h"
#include "ubertopo/uv/param/tutte_sd.h"
#include "ubertopo/uv/seam_pipeline.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace up = test::uvprobe;
namespace util = litestl::util;

namespace {

/* small meshes besides the ProbeDiff cases (N1, N2, F3), which always run */
const char *const kShortCases[] = {"N1", "N2", "F3", "T1", "G2", "C2", "F4", "P1"};

bool short_case(std::string_view id)
{
  for (const char *c : kShortCases) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

/* ---- running one family on one mesh ---- */

enum class Fam : uint8_t { Unwrap, Auto, Tutte, Lscm, Abf, Arap, TutteSd };

const char *fam_name(Fam f)
{
  switch (f) {
    case Fam::Unwrap: return "unwrap";
    case Fam::Auto: return "auto";
    case Fam::Tutte: return "tutte";
    case Fam::Lscm: return "lscm";
    case Fam::Abf: return "abf";
    case Fam::Arap: return "arap";
    case Fam::TutteSd: return "tutte_sd";
  }
  return "?";
}

uint16_t fam_bit(Fam f)
{
  switch (f) {
    case Fam::Unwrap: return expect::kUnwrap;
    case Fam::Auto: return expect::kAutoChart;
    case Fam::Tutte: return expect::kTutte;
    case Fam::Lscm: return expect::kLscm;
    case Fam::Abf: return expect::kAbf;
    case Fam::Arap: return expect::kArap;
    case Fam::TutteSd: return expect::kTutteSd;
  }
  return 0;
}

const uv::Method *method_of(Fam f)
{
  static const uv::TutteMethod tutte;
  static const uv::LscmMethod lscm;
  static const uv::AbfMethod abf;
  static const uv::ArapMethod arap;
  static const uv::TutteSdMethod tutte_sd;
  switch (f) {
    case Fam::Tutte: return &tutte;
    case Fam::Lscm: return &lscm;
    case Fam::Abf: return &abf;
    case Fam::Arap: return &arap;
    case Fam::TutteSd: return &tutte_sd;
    default: return nullptr;
  }
}

/** What one run keeps for the comparison. */
struct RunOut {
  uv::ChartSet cs;
  util::Vector<float2> uv;
  util::Vector<uint32_t> coedge_of;
  bool pipeline = false;
  std::array<uint32_t, uv::kChainSteps> ended_at{};
  uint32_t max_step = 0, splits = 0, cuts = 0;
  /* the pipeline's added seams (edge rows): cuts, splits, face pieces, automatic */
  util::Vector<uint32_t> cut_edges, split_edges, face_edges, auto_edges;
};

/* whether two pipeline runs whose edge rows match added different seams */
bool seams_differ(const RunOut &a, const RunOut &b)
{
  auto same = [](const util::Vector<uint32_t> &x, const util::Vector<uint32_t> &y) {
    if (x.size() != y.size()) {
      return false;
    }
    for (int i = 0; i < x.size(); i++) {
      if (x[i] != y[i]) {
        return false;
      }
    }
    return true;
  };
  return !same(a.cut_edges, b.cut_edges) || !same(a.split_edges, b.split_edges) ||
         !same(a.face_edges, b.face_edges) || !same(a.auto_edges, b.auto_edges);
}

/* called while the run's complex is alive (for the evaluator) */
using OnDone = std::function<void(const topo::ComplexBase &, const test::UvBuildReport &, RunOut &, ue::RunReport &,
                                  const uv::MethodOutput *)>;

template <geom::CoordType C>
bool run_mesh(const test::UvTestMesh &m, const geom::TileFrame &frame, Fam f, RunOut &out, const OnDone &done = {})
{
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(m, k, br, frame)) {
    return false;
  }
  const std::string_view layout = m.layouts.size() ? std::string_view(m.layouts[0].name.c_str()) : "main";
  if (!uv::has_layout(k, layout)) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  out = RunOut();
  out.coedge_of = br.coedge_of;
  ue::RunReport rep;
  if (f == Fam::Unwrap || f == Fam::Auto) {
    uv::AutoOptions ao;
    ao.mode = f == Fam::Auto ? uv::ChartingMode::Auto : uv::ChartingMode::Seams;
    uv::SeamResult r;
    if (uv::unwrap_auto(k, layout, tc, ao, r) != uv::ChartBuildCode::Ok) {
      return false;
    }
    out.pipeline = true;
    out.ended_at = r.report.ended_at;
    for (const uv::SeamRoot &x : r.report.root) {
      out.max_step = std::max(out.max_step, uint32_t(x.step));
    }
    out.splits = r.report.splits;
    out.cuts = r.report.cuts;
    ue::seam_run_report(r, rep);
    out.cut_edges = r.cut_edges;
    out.split_edges = r.split_edges;
    out.face_edges = r.face_edges;
    out.auto_edges = r.auto_edges;
    out.cs = std::move(r.charts);
    out.uv = std::move(r.uv);
    if (done) {
      done(k, br, out, rep, nullptr);
    }
    return true;
  }
  const uv::Method &meth = *method_of(f);
  uv::MethodFlips flips;
  if (uv::build_method_chart_set(meth, k, layout, tc, out.cs, &flips) != uv::ChartBuildCode::Ok) {
    return false;
  }
  uv::MethodInput mi;
  mi.k = &k;
  mi.layout = layout;
  mi.cs = &out.cs;
  uv::MethodOutput mo;
  uv::run_method(meth, mi, mo);
  ue::report_from_output(out.cs, mo, &flips, rep);
  out.uv = std::move(mo.uv);
  if (done) {
    done(k, br, out, rep, &mo);
  }
  return true;
}

bool run_mesh(uvcases::Coord coord, const test::UvTestMesh &m, const geom::TileFrame &frame, Fam f, RunOut &out,
              const OnDone &done = {})
{
  switch (coord) {
    case uvcases::Coord::Double: return run_mesh<double>(m, frame, f, out, done);
    case uvcases::Coord::Float: return run_mesh<float>(m, frame, f, out, done);
    case uvcases::Coord::Lattice: return run_mesh<geom::Lattice>(m, frame, f, out, done);
  }
  return false;
}

/** The content hash of @p m built in @p C, or false if it doesn't build. */
template <geom::CoordType C>
bool complex_hash(const test::UvTestMesh &m, const geom::TileFrame &frame, ident::PersistentId &out)
{
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(m, k, br, frame)) {
    return false;
  }
  out = topo::content_hash(k);
  return true;
}

bool complex_hash(uvcases::Coord coord, const test::UvTestMesh &m, const geom::TileFrame &frame,
                  ident::PersistentId &out)
{
  switch (coord) {
    case uvcases::Coord::Double: return complex_hash<double>(m, frame, out);
    case uvcases::Coord::Float: return complex_hash<float>(m, frame, out);
    case uvcases::Coord::Lattice: return complex_hash<geom::Lattice>(m, frame, out);
  }
  return false;
}

void compare(const RunOut &ref, const RunOut &pr, std::span<const uint32_t> src, double undo,
             up::ProbeDiffResult &d, bool rows_match = true)
{
  up::ProbeSide a{&ref.cs, std::span<const float2>(ref.uv.data(), ref.uv.size()),
                  std::span<const uint32_t>(ref.coedge_of.data(), ref.coedge_of.size())};
  up::ProbeSide b{&pr.cs, std::span<const float2>(pr.uv.data(), pr.uv.size()),
                  std::span<const uint32_t>(pr.coedge_of.data(), pr.coedge_of.size())};
  up::probe_diff(a, b, src, undo, d, rows_match);
}

/** log2 of a difference, for the tables ("=" for 0) */
util::string pow2_text(double v)
{
  char buf[32];
  if (v == 0.0) {
    snprintf(buf, sizeof(buf), "0");
  }
  else {
    snprintf(buf, sizeof(buf), "2^%d", int(std::floor(std::log2(v))));
  }
  return util::string(buf);
}

/* ---- part 1: the table's ProbeDiff entries ---- */

struct EntryTally {
  uint32_t runs = 0, pass = 0, over = 0, not_applicable = 0;
};

const uvcases::CaseRun *find_run(const util::Vector<uvcases::CaseRun> &runs, std::string_view id, uint32_t point)
{
  for (const uvcases::CaseRun &r : runs) {
    if (r.def->id == id && r.point == point) {
      return &r;
    }
  }
  return nullptr;
}

void probe_entries(bool verbose, EntryTally &t)
{
  const util::Vector<uvcases::CaseRun> runs = uvcases::enumerate(uvcases::Sweep::Default);
  const Fam fams[] = {Fam::Tutte, Fam::Lscm, Fam::Abf, Fam::Arap, Fam::TutteSd, Fam::Unwrap};
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  printf("ProbeDiff entries (float ulps of the chart diameter: direct for N1, N2, aligned for F3)\n");
  for (const uvcases::CaseRun &run : runs) {
    const std::string_view id(run.def->id);
    if (id != "N1" && id != "N2" && id != "F3") {
      continue;
    }
    for (const Fam f : fams) {
      util::Vector<const expect::Expect *> all, entries;
      ue::entries_for(run, fam_bit(f), all);
      for (const expect::Expect *e : all) {
        if (e->claim.kind == expect::Kind::Bounded && e->claim.q == expect::Quantity::ProbeDiff) {
          entries.append(e);
        }
      }
      if (entries.size() == 0) {
        continue;
      }
      /* the reference run named by the entries ("N2-p3"), all alike for one point */
      const std::string_view ref(entries[0]->claim.ref);
      const size_t dash = ref.find("-p");
      const uvcases::CaseRun *rr =
          find_run(runs, ref.substr(0, dash), uint32_t(atoi(std::string(ref.substr(dash + 2)).c_str())));
      UT_CHECK(rr != nullptr);
      if (!rr) {
        continue;
      }
      uvcases::CaseOut o, ro;
      UT_CHECK(uvcases::generate(run, o) && uvcases::generate(*rr, ro));
      /* N2 scales by 2^k: undo it */
      const double undo = id == "N2" ? std::ldexp(1.0, -int(run.def->sweep[run.point].v[0])) : 1.0;
      /* the corners correspond by index: the generators build the same
       * connectivity for every point compared */
      bool same_shape = o.mesh.corner_vert.size() == ro.mesh.corner_vert.size() &&
                        o.mesh.loop_start.size() == ro.mesh.loop_start.size();
      for (int i = 0; same_shape && i < o.mesh.corner_vert.size(); i++) {
        same_shape = o.mesh.corner_vert[i] == ro.mesh.corner_vert[i];
      }
      for (int i = 0; same_shape && i < o.mesh.loop_start.size(); i++) {
        same_shape = o.mesh.loop_start[i] == ro.mesh.loop_start[i];
      }
      UT_CHECK(same_shape);
      if (!same_shape) {
        continue;
      }
      /* N1 and N2 claim bit-identical UVs after the known undo: direct. F3's
       * axis maps leave the UV rotation free: aligned (§5.3) */
      const bool use_aligned = id == "F3";
      for (const uvcases::Coord coord : coords) {
        const uint8_t bit = uvcases::coord_bit(coord);
        if (!(o.coords & bit) || !(ro.coords & bit)) {
          continue;
        }
        util::Vector<const expect::Expect *> es;
        for (const expect::Expect *e : entries) {
          if (e->coords & bit) {
            es.append(e);
          }
        }
        if (es.size() == 0) {
          continue;
        }
        RunOut a, b;
        if (!run_mesh(coord, ro.mesh, ro.frame(coord), f, a)) {
          t.not_applicable++;
          printf("  n/a %s [%s] %s: the reference doesn't build\n", uvcases::label(run).c_str(),
                 uvcases::coord_name(coord), fam_name(f));
          continue;
        }
        up::ProbeDiffResult d;
        ue::EvalResult er;
        const bool ok = run_mesh(coord, o.mesh, o.frame(coord), f, b,
                                 [&](const topo::ComplexBase &k, const test::UvBuildReport &br, RunOut &r,
                                     ue::RunReport &rep, const uv::MethodOutput *mo) {
                                   compare(a, r, {}, undo, d);
                                   ue::ProbeMeasure pm;
                                   pm.diff = use_aligned ? d.aligned_ulps : d.direct_ulps;
                                   ue::EvalInput in;
                                   in.k = &k;
                                   in.cs = &r.cs;
                                   in.uv = std::span<const float2>(r.uv.data(), r.uv.size());
                                   in.out = mo;
                                   in.report = &rep;
                                   in.case_out = &o;
                                   in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
                                   in.probe = &pm;
                                   ue::evaluate(in, std::span<const expect::Expect *const>(es.data(), es.size()), er);
                                 });
        UT_CHECK(ok);
        if (!ok) {
          continue;
        }
        for (const ue::EntryResult &x : er.entries) {
          t.runs++;
          const bool pass = x.verdict == ue::Verdict::Pass;
          t.pass += pass;
          t.over += !pass;
          if (!pass || verbose) {
            printf("  %s %s [%s] %s vs %s: %s %.3g ulps (bound %.3g); relative to D: aligned %.3g, direct %.3g, "
                   "bit-identical %s, charts %u/%u%s\n",
                   pass ? "pass" : "OVER THE BOUND (measured, not gated)", uvcases::label(run).c_str(),
                   uvcases::coord_name(coord), fam_name(f), x.e->claim.ref, use_aligned ? "aligned" : "direct",
                   x.measured, x.bound, d.aligned, d.direct, d.bit_identical ? "yes" : "no",
                   d.charts_ref, d.charts_probe, d.same_structure ? "" : ", structure differs");
          }
        }
      }
    }
  }
  printf("ProbeDiff entries: %u measured, %u within the bound, %u over it (not gated), %u not applicable\n", t.runs,
         t.pass, t.over, t.not_applicable);
}

/* ---- part 2: the probes on case points ---- */

enum class Claim : uint8_t { Bits, Tol, None };

struct ProbeDef {
  const char *name;
  uint8_t coords;
  Claim claim;
};

const ProbeDef kProbes[] = {
    {"scale-20", uvcases::kDouble | uvcases::kFloat, Claim::Bits},
    {"scale+20", uvcases::kDouble | uvcases::kFloat, Claim::Bits},
    {"scale+7", uvcases::kDouble | uvcases::kFloat, Claim::Bits},
    {"translate", uvcases::kDouble, Claim::Bits},
    {"rot-cyclic", uvcases::kDouble | uvcases::kFloat, Claim::Tol},
    {"rot-signs", uvcases::kDouble | uvcases::kFloat, Claim::Tol},
    {"mirror", uvcases::kDouble | uvcases::kFloat, Claim::Tol},
    {"loop-heads", uvcases::kAllCoords, Claim::Tol},
    {"positions", uvcases::kAllCoords, Claim::Bits},
    {"polygons", uvcases::kAllCoords, Claim::Bits},
    {"ids-renum", uvcases::kAllCoords, Claim::None},
    {"jitter", uvcases::kDouble, Claim::None},
    {"rotate", uvcases::kDouble, Claim::None},
};
constexpr int kNumProbes = int(sizeof(kProbes) / sizeof(kProbes[0]));
constexpr double kJitter = 0x1p-20;

/** The translation of the "translate" probe: per axis the smallest power of
 * two at least twice the mesh's largest |coordinate|, if every coordinate
 * then translates exactly (false otherwise). */
bool exact_translation(const test::UvTestMesh &m, double3 &t)
{
  double mx = 0.0;
  for (const double3 &p : m.positions) {
    mx = std::max({mx, std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
  }
  if (!(mx > 0.0)) {
    return false;
  }
  const double s = std::ldexp(1.0, int(std::ceil(std::log2(mx))) + 1);
  t = double3(s, -s, s);
  for (const double3 &p : m.positions) {
    for (int a = 0; a < 3; a++) {
      if ((p[a] + t[a]) - t[a] != p[a]) {
        return false;
      }
    }
  }
  return true;
}

/* the mesh scaled by 2^k with its input UVs (pin targets) scaled too, so a
 * pinned chart scales with the mesh and the undo applies to it as well */
test::UvTestMesh scaled_with_uvs(const test::UvTestMesh &m, int k)
{
  test::UvTestMesh o = up::scaled_pow2(m, k);
  for (test::UvTestLayout &l : o.layouts) {
    for (float2 &u : l.uv) {
      u = float2(std::ldexp(u[0], k), std::ldexp(u[1], k));
    }
  }
  return o;
}

/* a rotation that isn't exact: 0.3 rad about the axis (1, 2, 3) (Rodrigues) */
test::UvTestMesh rotated(const test::UvTestMesh &m)
{
  const double n = std::sqrt(14.0), ax = 1.0 / n, ay = 2.0 / n, az = 3.0 / n, c = std::cos(0.3), s = std::sin(0.3);
  test::UvTestMesh o = m;
  for (double3 &p : o.positions) {
    const double3 q = p;
    const double d = ax * q[0] + ay * q[1] + az * q[2];
    const double cx = ay * q[2] - az * q[1], cy = az * q[0] - ax * q[2], cz = ax * q[1] - ay * q[0];
    p = double3(q[0] * c + cx * s + ax * d * (1 - c), q[1] * c + cy * s + ay * d * (1 - c),
                q[2] * c + cz * s + az * d * (1 - c));
  }
  return o;
}

/** Builds probe @p i of @p m: false if it doesn't apply. */
bool make_probe(int i, const test::UvTestMesh &m, uint64_t seed, test::UvTestMesh &out, util::Vector<uint32_t> &src,
                double &undo)
{
  src.clear();
  undo = 1.0;
  switch (i) {
    case 0: out = scaled_with_uvs(m, -20); undo = 0x1p20; return true;
    case 1: out = scaled_with_uvs(m, 20); undo = 0x1p-20; return true;
    case 2: out = scaled_with_uvs(m, 7); undo = 0x1p-7; return true;
    case 3: {
      double3 t;
      if (!exact_translation(m, t)) {
        return false;
      }
      out = up::translated(m, t);
      return true;
    }
    case 4: out = up::permuted_axes(m, {1, 2, 0}, {1, 1, 1}); return true;
    case 5: out = up::permuted_axes(m, {0, 1, 2}, {-1, -1, 1}); return true;
    case 6: out = up::permuted_axes(m, {0, 2, 1}, {1, 1, 1}); return true;
    case 7: out = up::rotated_loop_heads(m, seed + 1, &src); return true;
    case 8: out = up::permuted_positions(m, seed + 2, true); return true;
    case 9: out = up::permuted_polygons(m, seed + 3, true, &src); return true;
    case 10: out = up::permuted_polygons(up::permuted_positions(m, seed + 4, false), seed + 5, false, &src); return true;
    case 11: out = up::jittered(m, kJitter, seed + 6); return true;
    case 12: out = rotated(m); return true;
  }
  return false;
}

/** One probe's outcome on one case point. */
struct Cell {
  uint32_t runs = 0, identical = 0, na = 0;
  double aligned = 0.0, direct = 0.0;
  bool charts = false, step = false, flips = false, mirrored = false, tf = false, seams = false;
};

struct ProbeTally {
  uint32_t runs = 0, identical = 0, tol = 0, small = 0, medium = 0, large = 0, candidates = 0, na = 0;
  uint32_t same_complex = 0;
  double worst = 0.0, worst_ulps = 0.0;
};

/* the measure a probe's claim is about: direct where the UVs should be
 * equal after the undo, aligned where the UV rotation is free */
double measure(const up::ProbeDiffResult &d, Claim claim)
{
  return claim == Claim::Bits ? d.direct : d.aligned;
}

void add(Cell &c, ProbeTally &t, const up::ProbeDiffResult &d, const RunOut &a, const RunOut &b, Claim claim,
         bool seams)
{
  const bool identical = d.bit_identical && d.same_structure && d.charts_ref == d.charts_probe;
  const double v = measure(d, claim);
  c.runs++;
  c.identical += identical;
  c.aligned = std::max(c.aligned, v);
  c.direct = std::max(c.direct, d.direct);
  c.charts |= !d.same_structure;
  c.step |= a.ended_at != b.ended_at || a.max_step != b.max_step;
  c.flips |= d.flipped_ref != d.flipped_probe;
  c.tf |= d.tf_changed > 0;
  c.seams |= seams;
  c.mirrored |= d.mirrored > 0;
  t.runs++;
  t.identical += identical;
  if (!identical) {
    t.tol += v <= 0x1p-30;
    t.small += v > 0x1p-30 && v <= 0x1p-20;
    t.medium += v > 0x1p-20 && v <= 0x1p-10;
    t.large += v > 0x1p-10;
  }
  t.worst = std::max(t.worst, v);
  t.worst_ulps = std::max(t.worst_ulps, claim == Claim::Bits ? d.direct_ulps : d.aligned_ulps);
}

/* a probe whose mesh builds the reference's complex byte for byte (IDs
 * kept; the builder orders rows by ID): counted bit-identical unwrapped */
void add_same_complex(Cell &c, ProbeTally &t)
{
  c.runs++;
  c.identical++;
  t.runs++;
  t.identical++;
  t.same_complex++;
}

bool candidate(const up::ProbeDiffResult &d, const RunOut &a, const RunOut &b, Claim claim, bool seams)
{
  if (claim == Claim::None) {
    return !d.same_structure || d.mirrored > 0 || d.nonfinite > 0;
  }
  return !d.same_structure || seams || a.ended_at != b.ended_at || a.max_step != b.max_step ||
         d.flipped_ref != d.flipped_probe || d.mirrored > 0 || d.nonfinite > 0 || d.tf_changed > 0 ||
         measure(d, claim) > 0x1p-10;
}

void print_run(const char *tag, const util::string &lab, uvcases::Coord coord, Fam f, const ProbeDef &p,
               const up::ProbeDiffResult &d, const RunOut &a, const RunOut &b, bool seams)
{
  printf("%s %s [%s] %s %s: aligned %.3g, direct %.3g (%.3g ulps of D, angle %.3g), %s; charts %u -> %u%s; steps", tag,
         lab.c_str(), uvcases::coord_name(coord), fam_name(f), p.name, d.aligned, d.direct, d.direct_ulps, d.worst_angle,
         d.bit_identical ? "bit-identical" : "differs", d.charts_ref, d.charts_probe,
         d.same_structure ? "" : " (structure differs)");
  for (int s = 1; s < uv::kChainSteps; s++) {
    printf(" %u", a.ended_at[size_t(s)]);
  }
  printf(" ->");
  for (int s = 1; s < uv::kChainSteps; s++) {
    printf(" %u", b.ended_at[size_t(s)]);
  }
  printf("; flipped %u -> %u", d.flipped_ref, d.flipped_probe);
  if (d.mirrored) {
    printf("; MIRRORED %u", d.mirrored);
  }
  if (d.tf_changed > 0) {
    printf("; T(f) triangles changed %d", d.tf_changed);
  }
  if (seams) {
    printf("; added seams differ (cuts %d -> %d, splits %d -> %d, face pieces %d -> %d edges)", int(a.cut_edges.size()),
           int(b.cut_edges.size()), int(a.split_edges.size()), int(b.split_edges.size()), int(a.face_edges.size()),
           int(b.face_edges.size()));
  }
  if (d.one_sided || d.nonfinite) {
    printf("; one-sided corners %u, non-finite %u", d.one_sided, d.nonfinite);
  }
  if (p.claim == Claim::None && std::string_view(p.name) == "jitter") {
    printf("; aligned / eps %.3g", d.aligned / kJitter);
  }
  printf("\n");
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool all = args.heavy;
  for (int i = 1; i < argc; i++) {
    all |= std::string_view(argv[i]) == "--all";
  }
  const auto t_all = std::chrono::steady_clock::now();

  EntryTally et;
  if (!args.only || std::string_view(args.only) == "N1" || std::string_view(args.only) == "N2" ||
      std::string_view(args.only) == "F3")
  {
    probe_entries(args.verbose, et);
  }

  ProbeTally pt[kNumProbes];
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  /* the matrix: one row per case id (points and types folded), one cell per probe */
  struct Row {
    util::string id;
    Fam fam;
    Cell cell[kNumProbes];
  };
  util::Vector<Row> rows;
  uint32_t candidates = 0, probe_unbuilt = 0;
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (args.only ? std::string_view(args.only) != run.def->id : !all && !short_case(run.def->id)) {
      continue;
    }
    uvcases::CaseOut o;
    if (!uvcases::generate(run, o)) {
      continue;
    }
    const util::string lab = uvcases::label(run);
    const bool c4 = std::string_view(run.def->id) == "C4";
    for (int fi = 0; fi < (c4 ? 2 : 1); fi++) {
      const Fam f = fi == 0 ? Fam::Unwrap : Fam::Auto;
      Row *row = nullptr;
      for (Row &r : rows) {
        if (std::string_view(r.id) == run.def->id && r.fam == f) {
          row = &r;
        }
      }
      if (!row) {
        rows.append(Row{util::string(run.def->id), f, {}});
        row = &rows[rows.size() - 1];
      }
      for (const uvcases::Coord coord : coords) {
        const uint8_t bit = uvcases::coord_bit(coord);
        if (!(o.coords & bit)) {
          continue;
        }
        RunOut ref;
        if (!run_mesh(coord, o.mesh, o.frame(coord), f, ref)) {
          continue;
        }
        ident::PersistentId ref_hash{};
        UT_CHECK(complex_hash(coord, o.mesh, o.frame(coord), ref_hash));
        for (int pi = 0; pi < kNumProbes; pi++) {
          const ProbeDef &p = kProbes[pi];
          if (!(p.coords & bit)) {
            continue;
          }
          test::UvTestMesh pm;
          util::Vector<uint32_t> src;
          double undo = 1.0;
          if (!make_probe(pi, o.mesh, run.seed * 131 + run.point, pm, src, undo)) {
            pt[pi].na++;
            row->cell[pi].na++;
            continue;
          }
          const std::string_view pname(p.name);
          if (pname == "positions" || pname == "polygons") {
            /* IDs kept: the same complex, so the same UVs by construction.
             * A different complex is a harness bug (the builder's promise). */
            ident::PersistentId h{};
            const bool same = complex_hash(coord, pm, o.frame(coord), h) && h == ref_hash;
            UT_CHECK(same);
            if (same) {
              add_same_complex(row->cell[pi], pt[pi]);
              continue;
            }
          }
          RunOut pr;
          if (!run_mesh(coord, pm, o.frame(coord), f, pr)) {
            if (p.claim == Claim::None) {
              /* jitter and the inexact rotation move points off their
               * planes, so a face can stop being planar or projectable:
               * no claim, so not applicable */
              pt[pi].na++;
              row->cell[pi].na++;
              if (args.verbose) {
                printf("n/a %s [%s] %s %s: the moved mesh doesn't build\n", lab.c_str(),
                       uvcases::coord_name(coord), fam_name(f), p.name);
              }
              continue;
            }
            /* an exact probe mesh that doesn't build while its reference does */
            probe_unbuilt++;
            printf("PROBE DOESN'T BUILD %s [%s] %s %s\n", lab.c_str(), uvcases::coord_name(coord), fam_name(f),
                   p.name);
            continue;
          }
          up::ProbeDiffResult d;
          const bool rows_match = pname != "ids-renum";
          compare(ref, pr, std::span<const uint32_t>(src.data(), src.size()), undo, d, rows_match);
          const bool seams = rows_match && seams_differ(ref, pr);
          add(row->cell[pi], pt[pi], d, ref, pr, p.claim, seams);
          if (candidate(d, ref, pr, p.claim, seams)) {
            candidates++;
            pt[pi].candidates++;
            print_run("CANDIDATE", lab, coord, f, p, d, ref, pr, seams);
          }
          else if (args.verbose) {
            print_run("run", lab, coord, f, p, d, ref, pr, seams);
          }
        }
      }
    }
  }

  /* the matrix */
  printf("\nprobe matrix: worst difference / chart diameter as a power of two over the case's points and types "
         "(direct for scales, translate, positions, polygons; aligned for the rest); '=' every run bit-identical; "
         "'0' zero difference but not bit for bit (structure); letters: C chart structure changed, S fallback steps "
         "changed, F flip count changed, M mirrored, T T(f) triangles changed, E added seams differ; '-' not run\n");
  printf("%-10s", "case");
  for (int pi = 0; pi < kNumProbes; pi++) {
    printf(" %10s", kProbes[pi].name);
  }
  printf("\n");
  for (const Row &r : rows) {
    char name[32];
    snprintf(name, sizeof(name), "%s%s", r.id.c_str(), r.fam == Fam::Auto ? "/auto" : "");
    printf("%-10s", name);
    for (int pi = 0; pi < kNumProbes; pi++) {
      const Cell &c = r.cell[pi];
      char cell[40];
      if (c.runs == 0) {
        snprintf(cell, sizeof(cell), "%s", c.na ? "n/a" : "-");
      }
      else if (c.identical == c.runs) {
        snprintf(cell, sizeof(cell), "=");
      }
      else {
        snprintf(cell, sizeof(cell), "%s%s%s%s%s%s%s", c.aligned == 0.0 ? "0" : pow2_text(c.aligned).c_str() + 2,
                 c.charts ? "C" : "", c.seams ? "E" : "", c.step ? "S" : "", c.flips ? "F" : "", c.mirrored ? "M" : "",
                 c.tf ? "T" : "");
      }
      printf(" %10s", cell);
    }
    printf("\n");
  }
  printf("\nper probe: runs; bit-identical (of which the same complex, not unwrapped); else <= 2^-30, "
         "<= 2^-20, <= 2^-10, larger; candidates; not applicable; worst, and worst in float ulps of the chart diameter\n");
  for (int pi = 0; pi < kNumProbes; pi++) {
    const ProbeTally &t = pt[pi];
    printf("  %-10s %5u runs; %5u identical (%u); %4u, %4u, %4u, %4u; %3u candidates; %3u n/a; worst %s, %.3g ulps\n",
           kProbes[pi].name, t.runs, t.identical, t.same_complex, t.tol, t.small, t.medium, t.large, t.candidates,
           t.na, pow2_text(t.worst).c_str(), t.worst_ulps);
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_all).count();
  printf("probes: %u candidates for the owner, %u probe meshes that don't build; %.1f s\n", candidates,
         probe_unbuilt, secs);
  /* a harness failure, not a difference: the probe transforms are exact or
   * reorderings, so a probe mesh builds whenever its reference does */
  UT_CHECK(probe_unbuilt == 0);
  return ut_test_end();
}
