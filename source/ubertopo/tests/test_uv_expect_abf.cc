/* ABF++ against the expectation table (plan 2026-12-03-uv-phase3, W11): the
 * ABF++ family's entries and the floor on every case point of the sweep, in
 * double, float and Lattice.
 *
 * Usage: test_uv_expect_abf [--long] [-v] [--case ID] */

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/abf.h"

using namespace ubertopo;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  const uv::AbfMethod m;
  ue::run_family(m, expect::kAbf, args, {});
  return ut_test_end();
}
