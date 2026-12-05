/* LSCM against the expectation table (plan 2026-12-03-uv-phase3, W10b): the
 * LSCM family's entries and the floor on every case point of the sweep, in
 * double, float and Lattice. No entry is a known failure.
 *
 * Usage: test_uv_expect_lscm [--long] [-v] [--case ID] */

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/lscm.h"

using namespace ubertopo;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  const uv::LscmMethod m;
  ue::run_family(m, expect::kLscm, args, {});
  return ut_test_end();
}
