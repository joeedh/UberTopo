/* Tutte+SD against the expectation table (plan 2026-12-03-uv-phase3, W12):
 * the Tutte+SD family's entries and the floor on every case point of the
 * sweep, in double, float and Lattice.
 *
 * Usage: test_uv_expect_tutte_sd [--long] [-v] [--case ID] */

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/tutte_sd.h"

using namespace ubertopo;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  const uv::TutteSdMethod m;
  ue::run_family(m, expect::kTutteSd, args, {});
  return ut_test_end();
}
