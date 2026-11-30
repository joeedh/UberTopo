/* bench_txn_bytes (plan 2026-11-29-delegated-undo §11): what an edit on a
 * terrain with a large heightfield surface charges coredcc's undo budget
 * (txn_bytes), and what the commit costs, as the surface grows. Not in
 * ctest: run by hand.
 *
 * Before the S3 prep commit, every capture of a face row charged the face's
 * surface, so an attribute edit on one face cost about twice the surface.
 * Now only a transaction that changes the ref (setting or clearing a
 * surface) charges it. */

#include <chrono>
#include <cstdio>
#include <cstring>

#include "support/terrain_sheet.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/topo/edit/editor.h"

using namespace ubertopo;
using namespace ubertopo::topo;

namespace {

using Clock = std::chrono::steady_clock;

double us_since(Clock::time_point t0)
{
  return std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
}

/* the terrain sheet, with its faces and edges on a heightfield of n x n
 * samples (the sheet itself covers the first 21 x 21) */
bool build(test::TerrainSheet &ts, int n)
{
  if (!test::build_terrain(ts, false)) {
    return false;
  }
  ts.k().faces.group().template ensure<litestl::attr::Column<int32_t>>("tag");
  ts.field = ts.intern_field(0, n);
  Editor<double> ed(ts.k(), &ts.fx.j);
  if (ed.begin() != EditCode::Ok) {
    return false;
  }
  for (const EdgeRef e : ts.all_edges()) {
    if (ed.set_edge_curve(e, ts.drape(e, ts.field), 0, 1) != EditCode::Ok) {
      return false;
    }
  }
  for (const auto &row : ts.f) {
    for (const FaceRef f : row) {
      if (ed.set_face_surface(f, ts.field, false) != EditCode::Ok) {
        return false;
      }
    }
  }
  return ed.commit() == EditCode::Ok;
}

void run(int n, ValidateMode mode)
{
  test::TerrainSheet ts;
  if (!build(ts, n)) {
    printf("n=%d: build failed\n", n);
    return;
  }
  Journal<double> j;
  EditorOptions opt;
  opt.validate = mode;
  Editor<double> ed(ts.k(), &j, nullptr, opt);
  const uint64_t field = curves::entry_bytes(ts.k().geom, ts.field);
  const uint32_t ci = uint32_t(ts.k().faces.group().index_of("tag"));

  /* an attribute edit on a surfaced face, repeated */
  constexpr int kReps = 50;
  uint64_t attr_bytes = 0;
  double attr_us = 0;
  for (int r = 0; r < kReps; r++) {
    uint8_t b4[sizeof(int32_t)];
    const int32_t v = r + 1;
    memcpy(b4, &v, sizeof(v));
    uint64_t id = 0;
    const Clock::time_point t0 = Clock::now();
    ed.begin("tag");
    ed.set_attr(Grp::Faces, ts.f[1][1].i, ci, b4);
    ed.commit(&id);
    attr_us += us_since(t0);
    attr_bytes = j.txn_bytes(id);
  }

  /* clearing and setting a face's surface: these do charge it */
  uint64_t id = 0;
  Clock::time_point t0 = Clock::now();
  ed.begin("clear");
  ed.set_face_surface(ts.f[2][2], litestl::attr::PoolRef{}, false);
  ed.commit(&id);
  const double clear_us = us_since(t0);
  const uint64_t clear_bytes = j.txn_bytes(id);

  /* a barrier */
  t0 = Clock::now();
  ed.rebuild_regions(&id);
  const double barrier_us = us_since(t0);
  const uint64_t barrier_bytes = j.txn_bytes(id);

  printf("%s n=%5d  surface %9.2f MB | attr edit: %8llu B (%.4f of the surface), %8.1f us | "
         "clear surface: %9.2f MB (%.2fx), %8.1f us | barrier: %9.2f MB, %8.1f us\n",
         mode == ValidateMode::Full ? "full " : "local", n, field / 1e6, (unsigned long long)attr_bytes, double(attr_bytes) / double(field), attr_us / kReps,
         clear_bytes / 1e6, double(clear_bytes) / double(field), clear_us, barrier_bytes / 1e6, barrier_us);
}

} // namespace

int main()
{
  topo::register_column_types();
  /* Full is the editor's default, and what a ComplexBlock's editor uses
   * today; Local is what an interactive tool would run */
  for (ValidateMode mode : {ValidateMode::Full, ValidateMode::Local}) {
    for (int n : {21, 129, 513, 1025}) {
      run(n, mode);
    }
  }
  return 0;
}
