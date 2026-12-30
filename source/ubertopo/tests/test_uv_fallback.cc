/* The fallback chain and the report (plan 2026-12-03-uv-phase3 W13, as the
 * owner narrowed it on 2026-12-06; docs/plans/2026-12-07-uv-w13-fallback.md).
 *
 * Small meshes only, so the test is quick: two separate quad strips (two seam
 * charts), a non-planar grid (projected faces), a closed cube and a face with
 * a hole. Stub methods force each step of the chain once:
 *  - step 1: real LSCM requested;
 *  - step 2: the requested method fails;
 *  - step 3: LSCM also fails, or writes NaN (Failed by run_method, so its
 *    attempt reads NotSolved), or writes a mirrored layout as Ok (the chain's
 *    stub acceptance rejects it Flipped);
 *  - step 4: steps 1-3 fail; planar faces are projected, non-planar ones go
 *    through Tutte+SD; the closed cube goes there directly;
 *  - step 5: steps 1-4 fail.
 * Per chart: a chart accepted at step 1 keeps its UVs bit for bit whatever
 * happens to the other chart (forced to steps 2, 3 or 5, or with a method
 * that writes garbage over every chart), and they equal a run on its faces
 * alone. A simulated truncated-overlap leak is re-run alone and accepted.
 * Every run: every corner UV finite, the report's counts consistent. The run
 * is deterministic.
 *
 * test_uv_fallback --sweep (ctest test_uv_fallback_sweep, label long) runs
 * every default-sweep case point under 10^4 polygons in double, float and
 * Lattice: step 5 alone (every corner finite; rejected faces counted), and
 * the default chain (ABF++ requested), printing the step each point's charts
 * end on. It records; it doesn't optimize.
 *
 * Usage: test_uv_fallback [-v] [--sweep [--sample N R]] */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "gen/uv_cases/shapes.h"
#include "support/uv_mesh.h"
#include "support/uv_sample.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/chain.h"
#include "ubertopo/uv/param/methods.h"
#include "ubertopo/uv/report.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace util = litestl::util;
using uv::ChainStep;
using uv::MethodStatus;

namespace {

bool verbose = false;

/* ---- stub methods ---- */

uv::MethodTraits seam_traits(uv::ChartMode mode = uv::ChartMode::Seams)
{
  uv::MethodTraits t;
  t.charts = mode;
  t.param = true;
  return t;
}

class StubFail final : public uv::Method {
public:
  uv::ChartMode mode = uv::ChartMode::Seams;
  const char *name() const override
  {
    return "stub-fail";
  }
  const char *description() const override
  {
    return "fails every chart";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits(mode);
  }
  void run(const uv::MethodInput &, uv::MethodOutput &out) const override
  {
    for (uv::ChartOutcome &o : out.chart) {
      o = {MethodStatus::Failed, "stub: fail"};
    }
  }
};

class StubNanOk final : public uv::Method {
public:
  const char *name() const override
  {
    return "stub-nan";
  }
  const char *description() const override
  {
    return "NaN everywhere, status Ok";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits();
  }
  void run(const uv::MethodInput &, uv::MethodOutput &out) const override
  {
    for (float2 &p : out.uv) {
      p = float2(std::nanf(""), std::nanf(""));
    }
  }
};

/* LSCM's layout mirrored, status Ok, no report: the chain's stub acceptance
 * must reject it (Flipped). */
class StubFlipOk final : public uv::Method {
public:
  const char *name() const override
  {
    return "stub-flip";
  }
  const char *description() const override
  {
    return "LSCM mirrored, status Ok";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits();
  }
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override
  {
    uv::find_method("lscm")->run(in, out);
    for (float2 &p : out.uv) {
      p = float2(p[0], -p[1]);
    }
    for (uv::ChartOutcome &o : out.chart) {
      o = uv::ChartOutcome();
    }
    out.report.clear();
  }
};

/* LSCM, then chart @p bad failed. */
class StubFailChart final : public uv::Method {
public:
  uint32_t bad = 0;
  const char *name() const override
  {
    return "stub-fail-chart";
  }
  const char *description() const override
  {
    return "LSCM, one chart failed";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits();
  }
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override
  {
    uv::find_method("lscm")->run(in, out);
    if (bad < uint32_t(out.chart.size())) {
      out.chart[int(bad)] = {MethodStatus::Failed, "stub: this chart fails"};
    }
  }
};

/* Garbage over every chart (in scope or not), every chart Failed. */
class StubWriteAll final : public uv::Method {
public:
  const char *name() const override
  {
    return "stub-write-all";
  }
  const char *description() const override
  {
    return "writes every chart";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits();
  }
  void run(const uv::MethodInput &, uv::MethodOutput &out) const override
  {
    for (float2 &p : out.uv) {
      p = float2(1234.5f, -77.0f);
    }
    for (uv::ChartOutcome &o : out.chart) {
      o = {MethodStatus::Failed, "stub: write all"};
    }
  }
};

/* A truncated overlap test's leak, simulated: LSCM, but with more than one
 * chart in scope chart 0 is rejected Overlaps; alone it is honest. */
class StubLeak final : public uv::Method {
public:
  const char *name() const override
  {
    return "stub-leak";
  }
  const char *description() const override
  {
    return "chart 0 rejected Overlaps unless alone";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits();
  }
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override
  {
    uv::find_method("lscm")->run(in, out);
    uint32_t n = 0;
    for (const uint8_t s : in.solve) {
      n += s != 0;
    }
    if (n > 1 && out.report.size()) {
      out.report[0].accept = uv::AcceptCode::Overlaps;
      out.chart[0] = {MethodStatus::Failed, uv::accept_code_name(uv::AcceptCode::Overlaps)};
    }
  }
};

class StubIslands final : public uv::Method {
public:
  const char *name() const override
  {
    return "stub-islands";
  }
  const char *description() const override
  {
    return "reads the islands chart set";
  }
  uv::MethodTraits traits() const override
  {
    return seam_traits(uv::ChartMode::Islands);
  }
  void run(const uv::MethodInput &, uv::MethodOutput &) const override {}
};

/* three instances: the chain skips a step whose method is the same object
 * as an earlier step's */
const StubFail kFail, kFail2, kFail3;
const StubNanOk kNan;
const StubFlipOk kFlip;
const StubWriteAll kWriteAll;
const StubLeak kLeak;
const StubIslands kIslands;
StubFail make_fail_faces()
{
  StubFail s;
  s.mode = uv::ChartMode::Faces;
  return s;
}
const StubFail kFailFaces = make_fail_faces();

/* ---- meshes ---- */

/* Two separate 3 x 1 strips: two seam charts. */
test::UvTestMesh two_strips()
{
  test::UvTestMesh m;
  uvcases::flat_grid(m, 3, 1, 0.0, 0.0);
  uvcases::flat_grid(m, 3, 1, 0.0, 5.0);
  m.layout("main");
  return m;
}

/* A 3 x 3 grid with a bump: four non-planar quads (projected faces), five planar. */
test::UvTestMesh bumpy()
{
  test::UvTestMesh m;
  uvcases::grid(m, 3, 3, [](uint32_t x, uint32_t y) {
    const double z = x == 1 && y == 1 ? 0.4 : 0.0; /* the four cells at (1, 1) aren't planar */
    return double3(double(x), double(y), z);
  });
  m.layout("main");
  return m;
}

test::UvTestMesh cube()
{
  test::UvTestMesh m;
  const std::array<int32_t, 3> cell[] = {{0, 0, 0}};
  uvcases::voxels(m, cell, 1.0);
  m.layout("main");
  return m;
}

/* One square face with a square hole. */
test::UvTestMesh holed()
{
  test::UvTestMesh m;
  const uint32_t a = m.vertex(0, 0, 0), b = m.vertex(4, 0, 0), c = m.vertex(4, 4, 0), d = m.vertex(0, 4, 0);
  const uint32_t e = m.vertex(1, 1, 0), f = m.vertex(1, 3, 0), g = m.vertex(3, 3, 0), h = m.vertex(3, 1, 0);
  m.polygon({{a, b, c, d}, {e, f, g, h}});
  m.layout("main");
  return m;
}

/* ---- running ---- */

struct Run {
  uv::ParamResult r;
  bool built = false;
};

uint32_t not_finite(const uv::ParamResult &r)
{
  uint32_t n = 0;
  for (const float2 &p : r.corner_uv) {
    n += !uv::finite_uv(p);
  }
  return n;
}

/* The report's own consistency: counts add up, every chart that isn't Ok
 * has a reason on its last attempt, the final step is the last attempt's. */
void check_report(const uv::ParamResult &r)
{
  const uv::ParamReport &p = r.report;
  UT_CHECK(uint32_t(p.chart.size()) == r.charts.chart_count());
  uint32_t total = 0;
  for (const uint32_t n : p.ended_at) {
    total += n;
  }
  UT_CHECK(total == uint32_t(p.chart.size()));
  for (const uv::ChainChartReport &c : p.chart) {
    UT_CHECK(c.attempts > 0);
    const uv::ChainAttempt *last = c.last();
    if (last) {
      UT_CHECK(last->step == c.step);
      UT_CHECK((last->status == MethodStatus::Ok) == (c.status == MethodStatus::Ok));
      if (c.status != MethodStatus::Ok) {
        UT_CHECK(last->reason != nullptr);
      }
    }
    for (int i = 0; i < c.attempts; i++) {
      const uv::ChainAttempt &a = c.attempt[size_t(i)];
      if (a.status != MethodStatus::Ok) {
        UT_CHECK(a.reason != nullptr);
      }
      if (i + 1 < c.attempts) {
        UT_CHECK(a.status != MethodStatus::Ok);
        UT_CHECK(int(a.step) < int(c.attempt[size_t(i + 1)].step));
      }
    }
  }
}

template <geom::CoordType C>
bool run_mesh(const test::UvTestMesh &m, const uv::ChainOptions &opt, uv::ParamResult &out,
              std::span<const uint32_t> polys = {}, util::Vector<uint32_t> *face_of = nullptr)
{
  const geom::TileFrame frame;
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(m, k, br, frame)) {
    return false;
  }
  if (face_of) {
    *face_of = br.face_of;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  util::Vector<uint32_t> faces;
  for (const uint32_t p : polys) {
    faces.append(br.face_of[int(p)]);
  }
  const std::string_view layout = m.layouts.size() ? std::string_view(m.layouts[0].name.c_str()) : "main";
  if (uv::parameterize(k, layout, tc, opt, out, std::span<const uint32_t>(faces.data(), faces.size())) !=
      uv::ChartBuildCode::Ok) {
    return false;
  }
  UT_CHECK(not_finite(out) == 0);
  check_report(out);
  if (verbose) {
    util::string s;
    uv::format_report(out.report, s);
    printf("%s", s.c_str());
  }
  return true;
}

bool all_at(const uv::ParamResult &r, ChainStep s)
{
  for (const uv::ChainChartReport &c : r.report.chart) {
    if (c.step != s || c.status != MethodStatus::Ok) {
      return false;
    }
  }
  return r.report.chart.size() > 0;
}

/* The corner UVs of seam chart @p c, in corner order. */
util::Vector<float2> chart_corners(const uv::ParamResult &r, uint32_t c)
{
  util::Vector<float2> out;
  const uv::ChartView v = r.charts.chart(c);
  for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
    out.append(r.corner_uv[int(i)]);
  }
  return out;
}

bool same_bits(const util::Vector<float2> &a, const util::Vector<float2> &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), sizeof(float2) * size_t(a.size())) == 0);
}

/* ---- the steps ---- */

void test_step1()
{
  uv::ChainOptions o;
  o.requested = uv::find_method("lscm");
  uv::ParamResult r;
  UT_CHECK(run_mesh<double>(two_strips(), o, r));
  UT_CHECK(r.charts.chart_count() == 2);
  UT_CHECK(all_at(r, ChainStep::Requested));
  for (const uv::ChainChartReport &c : r.report.chart) {
    UT_CHECK(c.attempts == 1); /* step 2 is LSCM too: skipped */
    UT_CHECK(c.attempt[0].accept == uv::AcceptCode::Ok);
  }
  UT_CHECK(r.faces.chart_count() == 0);
}

void test_step2()
{
  uv::ChainOptions o;
  o.requested = &kFail;
  uv::ParamResult r;
  UT_CHECK(run_mesh<double>(two_strips(), o, r));
  UT_CHECK(all_at(r, ChainStep::Lscm));
  for (const uv::ChainChartReport &c : r.report.chart) {
    UT_CHECK(c.attempts == 2);
    UT_CHECK(c.attempt[0].status == MethodStatus::Failed && c.attempt[0].reason &&
             std::string_view(c.attempt[0].reason) == "stub: fail");
    UT_CHECK(std::string_view(c.attempt[1].method) == "lscm");
  }
}

void test_step3()
{
  {
    uv::ChainOptions o;
    o.requested = &kFail;
    o.lscm = &kNan;
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(two_strips(), o, r));
    UT_CHECK(all_at(r, ChainStep::TutteSd));
    for (const uv::ChainChartReport &c : r.report.chart) {
      UT_CHECK(c.attempts == 3);
      UT_CHECK(c.attempt[1].accept == uv::AcceptCode::NotSolved);
      UT_CHECK(c.attempt[1].reason && std::string_view(c.attempt[1].reason) == "non-finite output");
      UT_CHECK(std::string_view(c.attempt[2].method) == "tutte-sd");
    }
  }
  {
    uv::ChainOptions o;
    o.requested = &kFail;
    o.lscm = &kFlip;
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(two_strips(), o, r));
    UT_CHECK(all_at(r, ChainStep::TutteSd));
    for (const uv::ChainChartReport &c : r.report.chart) {
      UT_CHECK(c.attempt[1].accept == uv::AcceptCode::Flipped);
    }
  }
}

uv::ChainOptions fail_to(int last_failing)
{
  uv::ChainOptions o;
  o.requested = &kFail;
  if (last_failing >= 2) {
    o.lscm = &kFail2;
  }
  if (last_failing >= 3) {
    o.tutte_sd = &kFail3;
  }
  if (last_failing >= 4) {
    o.faces = &kFailFaces;
  }
  return o;
}

void test_step4()
{
  {
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(two_strips(), fail_to(3), r));
    UT_CHECK(all_at(r, ChainStep::Faces));
    UT_CHECK(r.faces.chart_count() == 6);
    for (uint32_t c = 0; c < r.charts.chart_count(); c++) {
      const uv::ChainChartReport &cr = r.report.chart[int(c)];
      UT_CHECK(cr.attempts == 4);
      UT_CHECK(cr.attempt[3].pieces == 3 && cr.attempt[3].pieces_ok == 3);
    }
    /* a planar unit square is projected isometrically: its UV area is 1 */
    double area = 0.0;
    const uv::ChartView v = r.faces.chart(0);
    for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
      const auto &tv = r.faces.judge.verts[int(t)];
      const float2 a = r.face_uv[int(tv[0])], b = r.face_uv[int(tv[1])], d = r.face_uv[int(tv[2])];
      area += 0.5 * ((double(b[0]) - a[0]) * (double(d[1]) - a[1]) - (double(b[1]) - a[1]) * (double(d[0]) - a[0]));
    }
    UT_CHECK(std::fabs(area - 1.0) < 1e-6);
  }
  {
    /* non-planar faces: Tutte+SD (its report names a start; the planar
     * projection's doesn't) */
    uv::ChainDebug dbg;
    uv::ChainOptions o = fail_to(3);
    o.debug = &dbg;
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(bumpy(), o, r));
    UT_CHECK(all_at(r, ChainStep::Faces));
    uint32_t sd = 0;
    for (const uv::ChartReport &cr : dbg.step[3].report) {
      sd += cr.start != uv::StartKind::None;
    }
    UT_CHECK(sd > 0 && sd < uint32_t(dbg.step[3].report.size()));
  }
  {
    /* the closed cube skips steps 1-3 with the real methods */
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(cube(), uv::ChainOptions(), r));
    UT_CHECK(r.charts.chart_count() == 1);
    UT_CHECK(r.report.chart[0].cls == uv::ChartClass::Closed);
    UT_CHECK(all_at(r, ChainStep::Faces));
    UT_CHECK(r.report.chart[0].attempts == 1);
    UT_CHECK(r.report.chart[0].attempt[0].pieces == 6);
  }
  {
    /* a face with a hole */
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(holed(), fail_to(3), r));
    UT_CHECK(all_at(r, ChainStep::Faces));
  }
}

void test_step5()
{
  const test::UvTestMesh meshes[] = {two_strips(), bumpy(), cube(), holed()};
  for (const test::UvTestMesh &m : meshes) {
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(m, fail_to(4), r));
    UT_CHECK(all_at(r, ChainStep::Projection));
    UT_CHECK(r.report.zeroed == 0);
    uv::ParamResult rf, rl;
    UT_CHECK(run_mesh<float>(m, fail_to(4), rf));
    UT_CHECK(all_at(rf, ChainStep::Projection));
    UT_CHECK(run_mesh<geom::Lattice>(m, fail_to(4), rl));
    UT_CHECK(all_at(rl, ChainStep::Projection));
  }
}

void test_refused_method()
{
  uv::ChainOptions o;
  o.requested = &kIslands;
  uv::ParamResult r;
  UT_CHECK(run_mesh<double>(two_strips(), o, r));
  UT_CHECK(all_at(r, ChainStep::Lscm));
  for (const uv::ChainChartReport &c : r.report.chart) {
    UT_CHECK(c.attempt[0].status == MethodStatus::Refused);
  }
  /* a step-4 method that doesn't read the Faces set: every face goes to 5 */
  uv::ChainOptions o4 = fail_to(3);
  o4.faces = &kFail; /* Seams mode */
  uv::ParamResult r4;
  UT_CHECK(run_mesh<double>(two_strips(), o4, r4));
  UT_CHECK(all_at(r4, ChainStep::Projection));
}

/* ---- per chart ---- */

void test_per_chart()
{
  const test::UvTestMesh m = two_strips();
  uv::ChainOptions base;
  base.requested = uv::find_method("lscm");
  uv::ParamResult ref;
  util::Vector<uint32_t> face_of;
  UT_CHECK(run_mesh<double>(m, base, ref, {}, &face_of));
  const util::Vector<float2> a_ref = chart_corners(ref, 0);

  /* A (chart 0) alone: the polygons whose faces are in it (face rows follow
   * persistent IDs, not polygon order) */
  util::Vector<uint32_t> polys_a;
  for (uint32_t p = 0; p < uint32_t(face_of.size()); p++) {
    if (ref.charts.chart_of_face[int(face_of[int(p)])] == 0) {
      polys_a.append(p);
    }
  }
  UT_CHECK(polys_a.size() == 3);
  uv::ParamResult alone;
  UT_CHECK(run_mesh<double>(m, base, alone, std::span<const uint32_t>(polys_a.data(), polys_a.size())));
  UT_CHECK(alone.charts.chart_count() == 1);
  UT_CHECK(same_bits(chart_corners(alone, 0), a_ref));

  StubFailChart fail_b;
  fail_b.bad = 1;
  struct Case {
    const char *what;
    uv::ChainOptions o;
    ChainStep b_step;
  };
  Case cases[4];
  cases[0] = {"B to step 2", {}, ChainStep::Lscm};
  cases[0].o.requested = &fail_b;
  cases[1] = {"B to step 3, garbage written over A", {}, ChainStep::TutteSd};
  cases[1].o.requested = &fail_b;
  cases[1].o.lscm = &kWriteAll;
  cases[2] = {"B to step 5", {}, ChainStep::Projection};
  cases[2].o.requested = &fail_b;
  cases[2].o.lscm = &kFail2;
  cases[2].o.tutte_sd = &kFail3;
  cases[2].o.faces = &kFailFaces;
  cases[3] = {"B to step 4", {}, ChainStep::Faces};
  cases[3].o.requested = &fail_b;
  cases[3].o.lscm = &kFail2;
  cases[3].o.tutte_sd = &kWriteAll;
  for (const Case &cs : cases) {
    uv::ParamResult r;
    UT_CHECK(run_mesh<double>(m, cs.o, r));
    const uv::ChainChartReport &a = r.report.chart[0], &b = r.report.chart[1];
    const bool ok = a.step == ChainStep::Requested && a.attempts == 1 && a.status == MethodStatus::Ok &&
                    b.step == cs.b_step && b.status == MethodStatus::Ok && same_bits(chart_corners(r, 0), a_ref);
    if (!ok) {
      fprintf(stderr, "per chart, %s: A step %d (%d attempts), B step %d\n", cs.what, int(a.step), a.attempts,
              int(b.step));
    }
    UT_CHECK(ok);
  }
}

void test_overlap_leak()
{
  uv::ChainOptions o;
  o.requested = &kLeak;
  uv::ParamResult r;
  UT_CHECK(run_mesh<double>(two_strips(), o, r));
  UT_CHECK(all_at(r, ChainStep::Requested));
  UT_CHECK(r.report.leak_reruns == 1);
}

void test_last_resort()
{
  float2 a[3] = {float2(1, 2), float2(std::nanf(""), 0), float2(3, 4)};
  UT_CHECK(uv::zero_if_not_finite(std::span<float2>(a, 3)));
  for (const float2 &p : a) {
    UT_CHECK(p[0] == 0.0f && p[1] == 0.0f);
  }
  float2 b[2] = {float2(1, 2), float2(3, 4)};
  UT_CHECK(!uv::zero_if_not_finite(std::span<float2>(b, 2)));
  UT_CHECK(b[1][0] == 3.0f);
}

void test_determinism()
{
  const uv::ChainOptions o = fail_to(3);
  uv::ParamResult r1, r2;
  UT_CHECK(run_mesh<double>(bumpy(), o, r1));
  UT_CHECK(run_mesh<double>(bumpy(), o, r2));
  UT_CHECK(r1.corner_uv.size() == r2.corner_uv.size() &&
           memcmp(r1.corner_uv.data(), r2.corner_uv.data(), sizeof(float2) * size_t(r1.corner_uv.size())) == 0);
}

/* ---- the sweep (--sweep) ---- */

template <geom::CoordType C> bool run_point(const uvcases::CaseOut &o, uvcases::Coord coord, const uv::ChainOptions &opt,
                                            uv::ParamResult &r)
{
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(o.mesh, k, br, o.frame(coord))) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  return uv::parameterize(k, layout, tc, opt, r) == uv::ChartBuildCode::Ok;
}

bool run_coord(const uvcases::CaseOut &o, uvcases::Coord coord, const uv::ChainOptions &opt, uv::ParamResult &r)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_point<double>(o, coord, opt, r);
    case uvcases::Coord::Float: return run_point<float>(o, coord, opt, r);
    case uvcases::Coord::Lattice: return run_point<geom::Lattice>(o, coord, opt, r);
  }
  return false;
}

void sweep(uvcases::Sample sample)
{
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  uint32_t points = 0, skipped = 0;
  std::array<uint64_t, uv::kChainSteps> ended{};
  uint64_t p5_faces = 0, p5_failed_charts = 0, p5_zeroed = 0, failed = 0, feedback = 0;
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (!sample.take(run)) {
      continue;
    }
    uvcases::CaseOut o;
    if (!uvcases::generate(run, o)) {
      continue;
    }
    if (o.mesh.polygons.size() >= 10000) {
      skipped++;
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      if (!(o.coords & uvcases::coord_bit(coord))) {
        continue;
      }
      uv::ParamResult r5;
      if (!run_coord(o, coord, fail_to(4), r5)) {
        continue;
      }
      points++;
      UT_CHECK(not_finite(r5) == 0);
      p5_faces += r5.faces.chart_count();
      p5_failed_charts += r5.report.failed;
      p5_zeroed += r5.report.zeroed;
      if (r5.report.failed) {
        printf("STEP5 %s [%s]: %u of %u charts not accepted at step 5\n", uvcases::label(run).c_str(),
               uvcases::coord_name(coord), r5.report.failed, r5.charts.chart_count());
      }
      uv::ParamResult r;
      if (!run_coord(o, coord, uv::ChainOptions(), r)) {
        continue;
      }
      UT_CHECK(not_finite(r) == 0);
      std::array<uint32_t, uv::kChainSteps> e = r.report.ended_at;
      for (int i = 0; i < uv::kChainSteps; i++) {
        ended[size_t(i)] += e[size_t(i)];
      }
      failed += r.report.failed;
      for (const uv::ChainChartReport &c : r.report.chart) {
        feedback += c.wants_feedback;
      }
      if (e[2] || e[3] || e[4] || e[5] || r.report.failed || verbose) {
        printf("CHAIN %s [%s]: charts %u, ended at 1:%u 2:%u 3:%u 4:%u 5:%u, failed %u", uvcases::label(run).c_str(),
               uvcases::coord_name(coord), r.charts.chart_count(), e[1], e[2], e[3], e[4], e[5], r.report.failed);
        for (const uv::ChainChartReport &c : r.report.chart) {
          if (c.step != ChainStep::Requested && c.attempts) {
            const uv::ChainAttempt &a = c.attempt[0];
            printf("; first rejection %s: %s", a.method ? a.method : "?", a.reason ? a.reason : "-");
            break;
          }
        }
        printf("\n");
      }
    }
  }
  printf("sweep: %u case points run, %u skipped (>= 10^4 polygons)\n", points, skipped);
  printf("step 5 alone: %llu faces, %llu charts not accepted, %llu faces zeroed\n", (unsigned long long)p5_faces,
         (unsigned long long)p5_failed_charts, (unsigned long long)p5_zeroed);
  printf("default chain: charts ended at 1:%llu 2:%llu 3:%llu 4:%llu 5:%llu; failed %llu; wants feedback %llu\n",
         (unsigned long long)ended[1], (unsigned long long)ended[2], (unsigned long long)ended[3],
         (unsigned long long)ended[4], (unsigned long long)ended[5], (unsigned long long)failed,
         (unsigned long long)feedback);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  bool do_sweep = false;
  for (int i = 1; i < argc; i++) {
    verbose |= std::string_view(argv[i]) == "-v";
    do_sweep |= std::string_view(argv[i]) == "--sweep";
  }
  if (do_sweep) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    sweep(uvcases::Sample(argc, argv));
    return ut_test_end();
  }
  test_step1();
  test_step2();
  test_step3();
  test_step4();
  test_step5();
  test_refused_method();
  test_per_chart();
  test_overlap_leak();
  test_last_resort();
  test_determinism();
  return ut_test_end();
}
