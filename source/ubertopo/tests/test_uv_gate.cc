/* The UV gate (plan 2026-12-16-ci-gate-tests): a few seconds of the UV methods on four small cases.
 * It is a ctest fixture setup: if it fails, the long UV tests don't run (CMakeLists.txt, "the gates").
 *
 * Each of the five methods runs the family sweep (test_uv_expect_<method>) on cases S1, S2, D1 and T8:
 * the table's entries for that family, and the floor on every point, in double, float and Lattice.
 * The oracle is the committed expectation table, so there is no golden file of its own.
 *
 * Keep it in step with the family tests' mains: a known failure listed there must be listed here too
 * (none is today). The family tests' extras are left out: ARAP's whole-sweep scalar-factorization
 * count, Tutte+SD's test_default_start, and the trail printers.
 *
 * Usage: test_uv_gate [-v] */

#include <cstdio>
#include <cstring>

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/tutte.h"
#include "ubertopo/uv/param/tutte_sd.h"

using namespace ubertopo;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

namespace {

/* planar grid, cylinder strip, hemisphere, single triangle / n-gon / holed face */
constexpr const char *kCases[] = {"S1", "S2", "D1", "T8"};

void run(const uv::Method &m, uint16_t family, bool verbose)
{
  for (const char *id : kCases) {
    ue::FamilyArgs args(0, nullptr);
    args.only = id;
    args.verbose = verbose;
    ue::run_family(m, family, args, {});
  }
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  bool verbose = false;
  for (int i = 1; i < argc; i++) {
    verbose |= std::strcmp(argv[i], "-v") == 0;
  }
  run(uv::LscmMethod(), expect::kLscm, verbose);
  run(uv::TutteMethod(uv::TutteWeights::MeanValue), expect::kTutte, verbose);
  /* uniform weights have no entries of their own: the floor only */
  run(uv::TutteMethod(uv::TutteWeights::Uniform), 0, verbose);
  run(uv::AbfMethod(), expect::kAbf, verbose);
  run(uv::ArapMethod(), expect::kArap, verbose);
  run(uv::TutteSdMethod(), expect::kTutteSd, verbose);
  return ut_test_end();
}
