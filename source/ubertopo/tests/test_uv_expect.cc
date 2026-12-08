/* Phase 2's expectation table (plan 2026-12-02-uv-generation §8, W8;
 * tests/gen/uv_cases/expect.h), and the provisional defaults phase 3 reads
 * (uv/param/defaults.h).
 *
 * Checks:
 *  (a) every registered case has entries, and every point of its sweep is
 *      covered by at least one (a TBD entry counts: it marks the owner's
 *      decision);
 *  (b) every entry is well formed (expect::check): a known case, points in
 *      its sweep, a family, a claim with a sane number, a reason, Blender
 *      evidence only where Blender applies, a reference run for probes;
 *  (c) a Refuse entry's polygon exists at every point it covers, and an
 *      entry naming "the case's faces" has faces with that code in the
 *      case's CaseOut;
 *  (d) no reason asks to match Blender (P4);
 *  (e) the defaults are ordered and positive;
 *  (f) every point a Blender-evidence entry covers has Blender data: the
 *      case point is one Blender can represent, and the stored manifest has
 *      it solved by every method (status ok, no "failed to solve" warning).
 *      So a point skipped for size, a heavy point or a failed run can't back
 *      a Blender entry.
 * It prints the counts per class, evidence and family; --list prints every
 * entry. */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/expect.h"
#include "gen/uv_cases/registry.h"
#include "support/json.h"
#include "ubertopo/uv/param/defaults.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvcases;
namespace ex = ubertopo::test::uvcases::expect;
namespace df = ubertopo::uv::defaults;
namespace util = litestl::util;
namespace json = ubertopo::test::json;

namespace {

void test_coverage()
{
  for (const CaseDef &d : all_cases()) {
    for (uint32_t p = 0; p < uint32_t(d.sweep.size()); p++) {
      util::Vector<const ex::Expect *> found;
      ex::find(d.id, p, found);
      if (found.size() == 0) {
        fprintf(stderr, "no expectation for %s point %u\n", d.id, p);
      }
      UT_CHECK(found.size() > 0);
    }
  }
}

void test_entries()
{
  for (const ex::Expect &e : ex::all_expects()) {
    const util::string err = ex::check(e);
    if (err.size()) {
      fprintf(stderr, "%s: %s (%s)\n", e.id ? e.id : "?", err.c_str(), ex::describe(e).c_str());
    }
    UT_CHECK(err.size() == 0);
    if (e.why) {
      UT_CHECK(std::strstr(e.why, "match Blender") == nullptr);
    }
  }
}

/* Does the case's output name faces with code @p c? */
bool case_names(const CaseOut &o, ex::Code c)
{
  if (c == ex::Code::NoTess) {
    return o.notess.size() > 0;
  }
  for (const ChartExpect &ce : o.charts) {
    for (const ExcludeExpect &x : ce.excluded) {
      if ((c == ex::Code::Virtual && x.code == uv::ExcludeCode::Virtual) ||
          (c == ex::Code::Aperture && x.code == uv::ExcludeCode::Aperture))
      {
        return true;
      }
    }
  }
  return false;
}

void test_refusals()
{
  for (const ex::Expect &e : ex::all_expects()) {
    if (e.claim.kind != ex::Kind::Refuse || e.claim.poly == ex::kNoPoly) {
      continue;
    }
    const CaseDef *d = find_case(e.id);
    UT_CHECK(d != nullptr);
    if (!d) {
      continue;
    }
    for (uint32_t p = 0; p < uint32_t(d->sweep.size()); p++) {
      if ((e.points & (1u << p)) == 0) {
        continue;
      }
      CaseOut o;
      UT_CHECK(generate(CaseRun{d, p, d->seeded ? kSeeds[0] : 0}, o));
      if (e.claim.poly >= 0) {
        UT_CHECK(uint32_t(e.claim.poly) < uint32_t(o.mesh.polygons.size()));
      }
      else {
        const bool named = case_names(o, e.claim.code);
        if (!named) {
          fprintf(stderr, "%s point %u names no face with %s\n", e.id, p, ex::code_name(e.claim.code));
        }
        UT_CHECK(named);
      }
    }
  }
}

/* (f): the manifest entry for @p key is solved by every method */
bool blender_solved(json::Ref cases, std::string_view key, const char *&why)
{
  for (json::Ref c = cases.first(); c.valid(); c = c.next()) {
    if (c.get("key").str() != key) {
      continue;
    }
    if (c.get("status").str() != "ok") {
      why = "not stored (n/a, skipped or an error)";
      return false;
    }
    for (json::Ref l = c.get("layouts").first(); l.valid(); l = l.next()) {
      for (json::Ref m = l.get("methods").first(); m.valid(); m = m.next()) {
        if (m.get("status").str() != "ok") {
          why = "a method failed";
          return false;
        }
        if (m.get("warnings").str().find("failed") != std::string_view::npos) {
          why = "Blender failed to solve an island";
          return false;
        }
      }
    }
    return true;
  }
  why = "not in the manifest (heavy or never exported)";
  return false;
}

void test_blender_points()
{
  util::Vector<char> text;
  util::string path = UT_UV_BLENDER_DATA_DIR;
  path += "/manifest.json";
  UT_CHECK(json::read_file(path.c_str(), text));
  json::Doc doc;
  UT_CHECK(doc.parse(std::string_view(text.data(), size_t(text.size()))));
  const json::Ref cases = doc.root().get("cases");
  UT_CHECK(cases.is_array());
  for (const ex::Expect &e : ex::all_expects()) {
    if (e.ev != ex::Evidence::Blender) {
      continue;
    }
    const CaseDef *d = find_case(e.id);
    if (!d) {
      continue; /* test_entries reports it */
    }
    for (uint32_t p = 0; p < uint32_t(d->sweep.size()); p++) {
      if ((e.points & (1u << p)) == 0) {
        continue;
      }
      CaseOut o;
      UT_CHECK(generate(CaseRun{d, p, d->seeded ? kSeeds[0] : 0}, o));
      UT_CHECK(o.blender == Blender::Applies);
      char key[64];
      for (const uint64_t s : kSeeds) {
        if (d->seeded) {
          snprintf(key, sizeof(key), "%s-p%u-s%llu", d->id, p, (unsigned long long)s);
        }
        else {
          snprintf(key, sizeof(key), "%s-p%u", d->id, p);
        }
        const char *why = "";
        const bool ok = blender_solved(cases, key, why);
        if (!ok) {
          fprintf(stderr, "Blender entry on %s: %s (%s)\n", key, why, ex::describe(e).c_str());
        }
        UT_CHECK(ok);
        if (!d->seeded) {
          break;
        }
      }
    }
  }
}

void test_defaults()
{
  /* near-degenerate implies thin: sin(smallest angle) <= 2 * 2A / L1^2,
   * because L2 >= L1 / 2 */
  UT_CHECK(df::kNearDegenerate > 0.0 && 2.0 * df::kNearDegenerate <= df::kThinSin);
  UT_CHECK(df::kThinSin > 0.0 && df::kThinSin < 0.5);
  UT_CHECK(df::kThinWeight > 0.0 && df::kThinWeight <= 1.0);
  UT_CHECK(df::kSpringWeight > 0.0 && df::kSpringWeight < df::kThinWeight);
  /* the clamp keeps [e, pi - 2e] non-empty and below the thin angle's scale */
  UT_CHECK(df::kAbfMinAngle > 0.0 && 3.0 * df::kAbfMinAngle < 3.141592653589793);
  UT_CHECK(df::kBoundAngleP95 > 0.0 && df::kBoundAreaP95 > 0.0);
  UT_CHECK(df::kMaxFeedbackRounds >= 1);
  for (const df::Budget b : {df::kDirect, df::kArapLocalGlobal, df::kAbfNewton, df::kSdNewton, df::kLbfgs,
                             df::kGradientDescent})
  {
    UT_CHECK(b.iterations >= 1 && b.evaluations >= b.iterations);
  }
  UT_CHECK(df::kStallIterations >= 1 && df::kLbfgsHistory >= 1);
  UT_CHECK(df::kEnergyFloorRel < df::kEnergyRel && df::kGradRel < df::kGradStallRel);
  for (const double t : {df::kEnergyFloorRel, df::kGradRel, df::kGradStallRel, df::kEnergyRel, df::kArapEnergyRel,
                         df::kCgResidualRel, df::kPivotRel, df::kRegularize, df::kPinUnmetRel})
  {
    UT_CHECK(t > 0.0 && t < 1.0);
  }
  UT_CHECK(df::kArmijo > 0.0 && df::kArmijo < 0.5);
  UT_CHECK(df::kBacktrack > 0.0 && df::kBacktrack < 1.0 && df::kMaxBacktracks >= 1);
  UT_CHECK(df::kFirstStepOfMaxStep > 0.0 && df::kFirstStepOfMaxStep < 1.0);
  UT_CHECK(df::kCgIterationsPerSqrtN >= 1 && df::kCgMinIterations >= 1);
  UT_CHECK(df::kRegularizeRetries >= 1 && df::kFlipsPerEdge >= 1);
  UT_CHECK(ex::kExactTol > 0.0 && ex::kExactTol < ex::kExactLoose && ex::kExactLoose < 1.0);
  UT_CHECK(ex::kProbeUlps >= 1.0 && ex::kProbeUlps * 0x1p-23 < ex::kExactTol);
  UT_CHECK(ex::kBlenderMargin >= 1.0);
}

void print_counts()
{
  int kinds[7] = {}, evidence[4] = {}, families[8] = {};
  int total = 0;
  for (const ex::Expect &e : ex::all_expects()) {
    total++;
    kinds[int(e.claim.kind)]++;
    evidence[int(e.ev)]++;
    for (int f = 0; f < 8; f++) {
      families[f] += (e.families >> f) & 1;
    }
  }
  printf("%d entries over %d cases\n", total, int(all_cases().size()));
  printf("by class:");
  for (int k = 0; k < 7; k++) {
    printf(" %s %d", ex::kind_name(ex::Kind(k)), kinds[k]);
  }
  printf("\nby evidence:");
  for (int k = 0; k < 4; k++) {
    printf(" %s %d", ex::evidence_name(ex::Evidence(k)), evidence[k]);
  }
  printf("\nby family:");
  for (int f = 0; f < 8; f++) {
    printf(" %s %d", ex::family_names(uint16_t(1u << f)).c_str(), families[f]);
  }
  printf("\n");
}

void print_list()
{
  for (const ex::Expect &e : ex::all_expects()) {
    const CaseDef *d = find_case(e.id);
    printf("%-4s ", e.id);
    if (e.points == ex::kAllPoints) {
      printf("all    ");
    }
    else {
      printf("p");
      for (uint32_t p = 0; d && p < uint32_t(d->sweep.size()); p++) {
        if (e.points & (1u << p)) {
          printf("%u", p);
        }
      }
      printf(" ");
    }
    printf("%s\n", ex::describe(e).c_str());
  }
}

} // namespace

int main(int argc, char **argv)
{
  for (int i = 1; i < argc; i++) {
    if (std::string_view(argv[i]) == "--list") {
      print_list();
      return 0;
    }
  }
  test_coverage();
  test_entries();
  test_refusals();
  test_blender_points();
  test_defaults();
  print_counts();
  return ut_test_end();
}
