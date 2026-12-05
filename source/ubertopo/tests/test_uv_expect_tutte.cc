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

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  const uv::TutteMethod m(uv::TutteWeights::MeanValue);
  ue::run_family(m, expect::kTutte, args, {});
  /* uniform weights have no entries of their own: the floor only */
  const uv::TutteMethod uniform(uv::TutteWeights::Uniform);
  ue::run_family(uniform, 0, args, {});
  return ut_test_end();
}
