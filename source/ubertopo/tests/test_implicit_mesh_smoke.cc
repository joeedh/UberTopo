/* implicit/mesh and shape/implicit: one model with coarse cells, all the way to a body with the full check. It runs in
 * every configuration, about a second under a sanitizer (plan 2026-12-30-implicit-mesher). */

#include "litestl/tests/test_harness.h"
#include "support/implicit_body.h"
#include "support/implicit_model.h"

using namespace implicit_test;

test_init;

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  {
    ModelFile file;
    test_assert(read_model(UT_IMPLICIT_DATA_DIR, "p1D0", file));
    MeshOptions options;
    std::copy_n(file.lo, 3, options.lo);
    std::copy_n(file.hi, 3, options.hi);
    options.cell = 2 * file.cell;
    options.meters_per_unit = meters_per_unit("p1D0");
    options.threads = 2;
    MadeBody made;
    make_body(file.formula, options, made);
    if (!made.ok) {
      fprintf(stderr, "%s\n", made.message().c_str());
    }
    test_assert(made.ok && made.report.small_places.searched_all);
    const Contents c(made.body);
    test_assert(c.spaces.size() == 1 && c.spaces[0].solid && c.bad_sides == 0 && c.spaces[0].volume > 0);
    printf("%d faces, %u repairs, %lld small places\n", int(c.parts.faces.size()), made.report.repairs,
           (long long)made.report.small_places.count);
  }
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
