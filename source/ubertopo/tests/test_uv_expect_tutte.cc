/* Tutte against the expectation table (plan 2026-12-03-uv-phase3, W10b):
 * mean-value weights ("tutte") on the Tutte family's entries, and uniform
 * weights ("tutte-uniform") on the floor, on every case point of the sweep
 * in double, float and Lattice.
 *
 * Usage: test_uv_expect_tutte [--long] [-v] [--case ID] */

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/tutte.h"

using namespace ubertopo;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

namespace {

/* F5's planar n-gons are regular only before the Lattice build snaps them to
 * the 2^-13 m quantum: the snapped polygon's sides differ by up to about a
 * quantum, more than Exact's 2^-14 tolerance allows, so placing it on a circle
 * by arc length doesn't reproduce it. LSCM, which needs no boundary, is
 * exact on the same input. An open question for the owner (W10b's note). */
constexpr const char *kF5Lattice = "the Lattice snap makes the regular polygon irregular beyond Exact's tolerance";
const ue::KnownFailure kKnown[] = {
    {"F5", 2, uvcases::kLattice, expect::Kind::Exact, expect::Quantity::Metric, kF5Lattice},
    {"F5", 3, uvcases::kLattice, expect::Kind::Exact, expect::Quantity::Metric, kF5Lattice},
    {"F5", 4, uvcases::kLattice, expect::Kind::Exact, expect::Quantity::Metric, kF5Lattice},
};

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  const uv::TutteMethod m(uv::TutteWeights::MeanValue);
  ue::run_family(m, expect::kTutte, args, kKnown);
  /* uniform weights have no entries of their own: the floor only */
  const uv::TutteMethod uniform(uv::TutteWeights::Uniform);
  ue::run_family(uniform, 0, args, {});
  return ut_test_end();
}
