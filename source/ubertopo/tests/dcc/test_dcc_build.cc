/* ubertopo_dcc build check (plan 2026-11-29-delegated-undo, S0): an UberTopo editor
 * and a coredcc history in one translation unit, built under UberTopo's flags. */

#include "ubertopo/topo/edit/editor.h"

#include "coredcc/base/runtime.h"
#include "coredcc/command/executor.h"

#include "../support/edit_fixture.h"
#include "../ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;

int main()
{
  topo::register_column_types();
  {
    test::Fixture<double> fx;
    UT_CHECK(fx.box());
    Editor<double> ed(fx.k, &fx.j);
    UT_CHECK(ed.depth() == 0);

    coredcc::LinearHistory history;
    UT_CHECK(history.cursor() == 0);
  }
  return ut_test_end();
}
