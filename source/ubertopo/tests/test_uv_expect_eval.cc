/* The expectation evaluator (support/uv_expect_eval.h, W10a) on hand-made
 * results:
 *  - an exact map: the planar baseline on the flat cases G1 and G2 passes
 *    their free-boundary entries (Exact, Flipped), through run_case, in
 *    double, float and Lattice;
 *  - a flipped map: G1's planar result with two UVs of one triangle swapped
 *    fails Exact and Flipped, each with a message, and a non-finite UV
 *    fails the floor;
 *  - a pinned map: P2's input UVs (a similarity of the isometry, pins met)
 *    pass Exact, PinResidual and Mirrored for LSCM; moving a hard pin fails
 *    PinResidual, naming the UV vertex;
 *  - the claims a result can't show without a report are NotMeasured, and
 *    a report makes them measured;
 *  - the table's Refuse entries whose codes the chart set shows (NoTess,
 *    ForcedSeam, PinConflict, PinIgnored) pass on F2, C5, T5, T11, P6 and
 *    P7, and the rest are NotMeasured without a report. */

#include <cmath>
#include <cstdio>
#include <cstring>

#include "gen/uv_cases/registry.h"
#include "support/uv_chart_check.h"
#include "support/uv_expect_eval.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/baseline.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::float2;
using test::uvcases::CaseOut;
using test::uvcases::CaseRun;
using test::uvcases::Coord;
using uv::ChartSet;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

CaseRun run_of(const char *id, uint32_t point)
{
  CaseRun r;
  r.def = uvcases::find_case(id);
  r.point = point;
  return r;
}

const ue::EntryResult *find_entry(const ue::EvalResult &r, expect::Kind k, expect::Quantity q = expect::Quantity::Metric)
{
  for (const ue::EntryResult &e : r.entries) {
    if (e.e->claim.kind == k && (k != expect::Kind::Bounded || e.e->claim.q == q)) {
      return &e;
    }
  }
  return nullptr;
}

/* a case built in double, its chart set in Seams mode, and one result */
struct Hand {
  CaseOut o;
  test::uvc::Case<double> *kc = nullptr;
  ChartSet cs;
  util::Vector<float2> uv;
  util::Vector<const expect::Expect *> entries;

  ~Hand()
  {
    delete kc;
  }
  bool make(const char *id, uint32_t point, uint16_t family)
  {
    CaseRun r = run_of(id, point);
    if (!r.def || !uvcases::generate(r, o)) {
      return false;
    }
    kc = new test::uvc::Case<double>(o.mesh, o.frame(Coord::Double));
    if (!kc->ok || kc->charts(cs) != uv::ChartBuildCode::Ok) {
      return false;
    }
    ue::entries_for(r, family, entries);
    return true;
  }
  void planar()
  {
    uv::PlanarMethod m;
    uv::MethodInput mi;
    mi.k = &kc->k;
    mi.layout = o.mesh.layouts[0].name.c_str();
    mi.cs = &cs;
    uv::MethodOutput mo;
    uv::run_method(m, mi, mo);
    uv = mo.uv;
  }
  void eval(ue::EvalResult &out, const ue::RunReport *rep = nullptr)
  {
    ue::EvalInput in;
    in.k = &kc->k;
    in.cs = &cs;
    in.uv = std::span<const float2>(uv.data(), uv.size());
    in.report = rep;
    in.case_out = &o;
    in.face_of = std::span<const uint32_t>(kc->rep.face_of.data(), kc->rep.face_of.size());
    ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), out);
  }
};

void test_exact()
{
  uv::PlanarMethod planar;
  for (const char *id : {"G1", "G2"}) {
    const uvcases::CaseDef *def = uvcases::find_case(id);
    for (const Coord cc : {Coord::Double, Coord::Float, Coord::Lattice}) {
      uint32_t runs = 0;
      for (uint32_t pt = 0; pt < uint32_t(def->sweep.size()); pt++) {
        ue::EvalResult r;
        if (!ue::run_case(run_of(id, pt), cc, planar, expect::kLscm, r)) {
          continue;
        }
        runs++;
        if (!r.ok()) {
          fprintf(stderr, "%s point %u %s:\n%s", id, pt, uvcases::coord_name(cc), r.text().c_str());
        }
        UT_CHECK(r.ok() && r.fail == 0 && r.pass >= 1 && r.failures().size() == 0);
        const ue::EntryResult *ex = find_entry(r, expect::Kind::Exact);
        UT_CHECK(ex && ex->verdict == ue::Verdict::Pass && ex->measured <= ex->bound);
        if (pt == 0 && cc == Coord::Double) {
          printf("planar on %s point 0:\n%s", id, r.text().c_str());
        }
      }
      UT_CHECK(runs >= 1);
    }
  }
}

void test_flipped()
{
  Hand h;
  UT_CHECK(h.make("G1", 0, expect::kLscm));
  h.planar();
  /* swap two UVs of the first triangle: it flips, and the rest keep the
   * chart's orientation */
  const auto &tv = h.cs.judge.verts[0];
  const float2 a = h.uv[int(tv[0])];
  h.uv[int(tv[0])] = h.uv[int(tv[1])];
  h.uv[int(tv[1])] = a;
  ue::EvalResult r;
  h.eval(r);
  const ue::EntryResult *ex = find_entry(r, expect::Kind::Exact);
  const ue::EntryResult *fl = find_entry(r, expect::Kind::Bounded, expect::Quantity::Flipped);
  UT_CHECK(ex && ex->verdict == ue::Verdict::Fail && strstr(ex->msg.c_str(), "chart 0") &&
           strstr(ex->msg.c_str(), "flipped"));
  UT_CHECK(fl && fl->verdict == ue::Verdict::Fail && fl->measured >= 1.0 && fl->msg.size() > 0);
  UT_CHECK(!r.ok() && r.survive && strstr(r.failures().c_str(), "FAIL"));
  printf("G1 with a triangle flipped:\n%s", r.failures().c_str());

  /* a UV that isn't finite fails the floor */
  h.uv[int(tv[2])] = float2(NAN, 0.0f);
  h.eval(r);
  UT_CHECK(!r.survive && strstr(r.survive_msg.c_str(), "aren't finite"));
  UT_CHECK(strstr(r.failures().c_str(), "Survive"));
  /* and so does the wrong count of UVs */
  h.uv.resize(h.uv.size() - 1);
  h.eval(r);
  UT_CHECK(!r.survive && r.fail == r.entries.size());
}

void test_pinned()
{
  Hand h;
  UT_CHECK(h.make("P2", 0, expect::kLscm));
  UT_CHECK(uv::gather_uvs(h.kc->k, h.o.mesh.layouts[0].name.c_str(), h.cs, h.uv));
  ue::EvalResult r;
  h.eval(r);
  if (!r.ok()) {
    fprintf(stderr, "P2 input:\n%s", r.text().c_str());
  }
  UT_CHECK(r.ok() && r.pass == 3);
  const ue::EntryResult *pr = find_entry(r, expect::Kind::Bounded, expect::Quantity::PinResidual);
  UT_CHECK(pr && pr->verdict == ue::Verdict::Pass && pr->measured == 0.0);
  printf("P2's input UVs:\n%s", r.text().c_str());

  /* move a hard pin by 1/64 */
  uint32_t pinned = topo::NONE;
  for (uint32_t u = 0; u < h.cs.uv_count() && pinned == topo::NONE; u++) {
    if (h.cs.uv_pin[int(u)] == uv::PinTarget::Kind::Hard) {
      pinned = u;
    }
  }
  UT_CHECK(pinned != topo::NONE);
  h.uv[int(pinned)][0] += 1.0f / 64.0f;
  h.eval(r);
  pr = find_entry(r, expect::Kind::Bounded, expect::Quantity::PinResidual);
  char want[64];
  snprintf(want, sizeof(want), "UV vertex %u is", pinned);
  UT_CHECK(pr && pr->verdict == ue::Verdict::Fail && pr->measured == 1.0 / 64.0 && strstr(pr->msg.c_str(), want));
  /* an isometry with one vertex moved isn't exact either */
  const ue::EntryResult *ex = find_entry(r, expect::Kind::Exact);
  UT_CHECK(ex && ex->verdict == ue::Verdict::Fail);
  printf("P2 with a pin moved:\n%s", r.failures().c_str());
}

void test_report()
{
  /* F3's NonDelaunay entry needs the flip pass's report */
  Hand h;
  UT_CHECK(h.make("F3", 0, expect::kLscm));
  h.planar();
  ue::EvalResult r;
  h.eval(r);
  const ue::EntryResult *nd = find_entry(r, expect::Kind::Bounded, expect::Quantity::NonDelaunay);
  UT_CHECK(nd && nd->verdict == ue::Verdict::NotMeasured && nd->msg.size() > 0 && r.not_measured >= 1);
  ue::RunReport rep;
  rep.nondelaunay = 0;
  rep.cloned = 16;
  h.eval(r, &rep);
  nd = find_entry(r, expect::Kind::Bounded, expect::Quantity::NonDelaunay);
  UT_CHECK(nd && nd->verdict == ue::Verdict::Pass);
  rep.nondelaunay = 3;
  h.eval(r, &rep);
  nd = find_entry(r, expect::Kind::Bounded, expect::Quantity::NonDelaunay);
  UT_CHECK(nd && nd->verdict == ue::Verdict::Fail && nd->measured == 3.0);
  /* over budget fails the floor */
  rep.nondelaunay = 0;
  rep.within_budget = false;
  h.eval(r, &rep);
  UT_CHECK(!r.survive && strstr(r.survive_msg.c_str(), "budget"));

  /* hand-made claims: Cut, Fallback, Refuse and Tbd */
  static const expect::Expect cut{"F3", expect::kAllPoints, expect::kUnwrap, expect::cut(2), expect::kTheory, "t"};
  static const expect::Expect fb{"F3", expect::kAllPoints, expect::kUnwrap, expect::fallback(1), expect::kTheory, "t"};
  static const expect::Expect ref{"F3", expect::kAllPoints, expect::kUnwrap, expect::refuse(expect::Code::NotDisk),
                                  expect::kTheory, "t"};
  static const expect::Expect ex_virtual{"F3", expect::kAllPoints, expect::kUnwrap,
                                         expect::refuse(expect::Code::Virtual), expect::kTheory, "t"};
  static const expect::Expect tbd{"F3", expect::kAllPoints, expect::kUnwrap, expect::tbd(), expect::kTheory, "t"};
  h.entries.clear();
  for (const expect::Expect *e : {&cut, &fb, &ref, &ex_virtual, &tbd}) {
    h.entries.append(e);
  }
  h.eval(r);
  UT_CHECK(r.entries.size() == 5 && r.entries[0].verdict == ue::Verdict::NotMeasured &&
           r.entries[1].verdict == ue::Verdict::NotMeasured && r.entries[2].verdict == ue::Verdict::NotMeasured);
  UT_CHECK(r.entries[3].verdict == ue::Verdict::Fail && r.entries[4].verdict == ue::Verdict::NotMeasured);
  ue::RunReport rr;
  rr.pieces = 2;
  rr.cuts = 1;
  rr.fallback_step = 2;
  rr.refusals.append(ue::Refusal{expect::Code::NotDisk, topo::NONE, 0});
  h.eval(r, &rr);
  UT_CHECK(r.entries[0].verdict == ue::Verdict::Pass && r.entries[1].verdict == ue::Verdict::Fail &&
           r.entries[2].verdict == ue::Verdict::Pass);
  UT_CHECK(strstr(r.entries[1].msg.c_str(), "step 2"));
  rr.cuts = 0;
  h.eval(r, &rr);
  UT_CHECK(r.entries[0].verdict == ue::Verdict::Fail);
}

/* the table's refusals the chart set shows */
void test_refuse()
{
  uint32_t passed = 0;
  for (const char *id : {"F2", "C5", "T5", "T11", "P6", "P7"}) {
    const uvcases::CaseDef *def = uvcases::find_case(id);
    UT_CHECK(def != nullptr);
    if (!def || def->status != uvcases::Status::Built) {
      continue;
    }
    for (uint32_t pt = 0; pt < uint32_t(def->sweep.size()); pt++) {
      Hand h;
      UT_CHECK(h.make(id, pt, expect::kAllFamilies));
      h.planar();
      util::Vector<const expect::Expect *> refuse;
      for (const expect::Expect *e : h.entries) {
        if (e->claim.kind == expect::Kind::Refuse) {
          refuse.append(e);
        }
      }
      h.entries = refuse;
      ue::EvalResult r;
      h.eval(r);
      for (const ue::EntryResult &e : r.entries) {
        const expect::Code c = e.e->claim.code;
        const bool from_cs = c == expect::Code::NoTess || c == expect::Code::Virtual || c == expect::Code::Aperture ||
                             c == expect::Code::ForcedSeam || c == expect::Code::PinConflict ||
                             c == expect::Code::PinIgnored;
        if (from_cs) {
          if (e.verdict != ue::Verdict::Pass) {
            fprintf(stderr, "%s point %u: %s: %s\n", id, pt, expect::describe(*e.e).c_str(), e.msg.c_str());
          }
          UT_CHECK(e.verdict == ue::Verdict::Pass);
          passed += e.verdict == ue::Verdict::Pass;
        }
        else {
          UT_CHECK(e.verdict == ue::Verdict::NotMeasured);
        }
      }
      printf("%s point %u: %u refusals pass, %u not measured\n", id, pt, r.pass, r.not_measured);
    }
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_exact();
  test_flipped();
  test_pinned();
  test_report();
  test_refuse();
  return ut_test_end();
}
