/* implicit/mesh and shape/implicit: the models of the experiment on 5 grids each, to a body that passes the full check
 * (plan 2026-12-30-implicit-mesher). data/implicit/mesh/models.txt has what the prototype makes of them before the
 * rounding. The grids differ by a part of a cell, by which the lower corner of the model's space is moved out.
 *
 *   test_implicit_models                 all
 *   test_implicit_models --sample 5 0    each model on one grid, not always the same */

#include <cstdlib>
#include <cstring>

#include "litestl/tests/test_harness.h"
#include "support/implicit_body.h"
#include "support/implicit_mesh_check.h"
#include "support/implicit_model.h"

using namespace implicit_test;
using namespace ubertopo;

test_init;

int main(int argc, char **argv)
{
  const int every = argc > 3 ? atoi(argv[2]) : 1, first = argc > 3 ? atoi(argv[3]) : 0;
  const size_t baseline = litestl::alloc::getMemorySize();
  FILE *file = fopen(UT_IMPLICIT_DATA_DIR "/mesh/models.txt", "rb");
  test_assert(file != nullptr);
  if (!file) {
    return test_end();
  }
  char name[64];
  int grid, pieces, number = 0;
  double shift[3];
  long long vertices, triangles;
  for (; fscanf(file, "%63s %d %lf %lf %lf %lld %lld %d", name, &grid, shift, shift + 1, shift + 2, &vertices, &triangles,
                &pieces) == 8;
       number++)
  {
    if ((number / 5 + grid) % every != first) {
      continue;
    }
    ModelFile model;
    test_assert(read_model(UT_IMPLICIT_DATA_DIR, name, model));
    MeshOptions options;
    for (int a = 0; a < 3; a++) {
      options.lo[a] = model.lo[a] - shift[a] * model.cell;
      options.hi[a] = model.hi[a];
    }
    options.cell = model.cell;
    options.meters_per_unit = meters_per_unit(name);
    options.threads = 4;
    {
      implicit::Model built;
      ContourMesh contour;
      implicit::MeshReport report;
      implicit::MeshFault fault;
      test_assert(!built.build(model.formula) && make_contour(built, options, contour, report, fault));
      const Topology t = topology(contour);
      const bool same = int64_t(contour.vertices.size()) == vertices && int64_t(contour.triangle_count()) == triangles &&
                        t.manifold() && t.pieces == pieces;
      if (!same) {
        fprintf(stderr, "%s on grid %d: %zu vertices, %zu triangles, %lld pieces\n", name, grid, contour.vertices.size(),
                contour.triangle_count(), (long long)t.pieces);
      }
      test_assert(same);
    }
    MadeBody made;
    make_body(model.formula, options, made);
    printf("%s on grid %d: %lld triangles, %u repairs, %u dropped, %lld small places %s\n", name, grid, triangles,
           made.report.repairs, made.report.dropped_pieces, (long long)made.report.small_places.count,
           made.message().c_str());
    fflush(stdout);
    test_assert(made.ok && made.report.small_places.searched_all && made.report.small_places.count == 0);
    const Contents c(made.body);
    test_assert(c.bad_sides == 0 && c.spaces.size() + made.report.dropped_pieces == size_t(pieces) && c.spaces[0].solid);
  }
  fclose(file);
  test_assert(number == 110);
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
