#include <chrono>
#include <cstdio>
#include <cstdlib>
#include "support/implicit_random.h"
#include "ubertopo/implicit/mesh/mesher.h"
using namespace implicit_test;
using namespace ubertopo;
using namespace ubertopo::implicit;
int main(int argc, char **argv)
{
  const int first = atoi(argv[1]), end = atoi(argv[2]), every = atoi(argv[3]);
  const double fixed = atof(argv[4]); /* steps in a cell, 0: as the test */
  for (int i = first; i < end; i += every) {
    Random r(uint64_t(i) * 7919 + 1);
    const Formula formula = random_formula(r, 4 + int(r.below(30)));
    const double size = r.between(1, 2.5), cell = r.between(0.06, 0.2);
    MeshOptions o{{-size, -size, -size}, {size, size, size}, cell};
    o.meters_per_unit = r.magnitude(-1.8, 0);
    if (fixed > 0) o.meters_per_unit = fixed * (1 + 1e-9) / 8192 / cell;
    o.find_small = false;
    Model model;
    if (model.build(formula)) continue;
    TriangleMesh mesh; Pieces pieces; MeshReport report; MeshFault fault;
    const auto t0 = std::chrono::steady_clock::now();
    printf("BEGIN %d\n", i);
    const bool ok = make_mesh(model, o, mesh, pieces, report, fault);
    double w = 0;
    for (int a = 0; a < 3; a++) w = std::max(w, report.widest_dropped.hi[a] - report.widest_dropped.lo[a]);
    printf("RESULT %d %d %d %u %u %.3f %zu %d %.0f\n", i, int(ok), int(fault.kind), report.repairs, report.dropped_pieces, w / cell,
           mesh.triangle_count(), int(pieces.list.size()), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    fflush(stdout);
  }
}
