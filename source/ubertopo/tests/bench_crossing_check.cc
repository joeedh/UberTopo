/* bench_crossing_check: how long edits take whose faces are checked for crossings
 * through the editor's grid of cells. Reported, not gated; not in ctest.
 *   bench_crossing_check cut <n>        a box cut into n x n columns in two calls, then its corners moved
 *   bench_crossing_check planes <n>     the same box, every plane a transaction of its own
 *   bench_crossing_check splits <n>     the same box, checked after every single split
 *   bench_crossing_check made <n>       the same box, built with all of its faces, then its corners moved
 *   bench_crossing_check bands <n>      a box of 100 x 100 x 1 cut into n long narrow bands
 * A third number says how often the corners are moved: 10 times if it is left out.
 * The box has 2 n^2 + 4 n faces: 7,440 for n = 60 and 20,400 for n = 100. */

#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

#include "gen/bench_models.h"
#include "support/cut_box.h"
#include "ubertopo/topo/edit/editor.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;

namespace {

/* the time of some moves, one transaction each: the first, and the median of the others */
template <typename F>
void moves(Editor<double> &ed, const char *what, int steps, const std::vector<VertRef> &verts, F &&at)
{
  std::vector<geom::Point<double>> from, to(verts.size());
  for (const VertRef v : verts) {
    from.push_back(ed.complex().pos(v));
  }
  double first = 0;
  std::vector<double> later;
  for (int step = 1; step <= steps; step++) {
    for (size_t i = 0; i < verts.size(); i++) {
      to[i] = at(from[i], step);
    }
    const auto t0 = Clock::now();
    const EditCode c = ed.set_positions(verts, to);
    const double ms = ms_since(t0);
    if (c != EditCode::Ok) {
      printf("  %s: %s\n", what, edit_code_name(c));
      return;
    }
    (step == 1 ? first = ms : later.emplace_back(ms));
  }
  printf("  %s (%zu corners): first %.1f ms, then %.1f ms\n", what, verts.size(), first, median(later));
}

void move_corners(Editor<double> &ed, int steps)
{
  const Complex<double> &k = ed.complex();
  std::vector<VertRef> some, all;
  k.verts.for_each_live([&](uint32_t v) {
    const auto p = k.pos(VertRef(v));
    all.push_back(VertRef(v));
    if (p[1] == 0 && p[0] > 0 && p[0] < 4 && p[2] > 0 && p[2] < 4 && some.size() < 400) {
      some.push_back(VertRef(v));
    }
  });
  moves(ed, "some corners", steps, some, [](geom::Point<double> p, int step) {
    p[0] += 0.0005 * step;
    return p;
  });
  moves(ed, "all corners", steps, all, [](geom::Point<double> p, int step) {
    p[0] *= 1 + 0.001 * step;
    return p;
  });
}

bool step(Editor<double> &ed, const char *what, EditCode c, Clock::time_point t0)
{
  printf("  %s: %.0f ms, %u faces, %s\n", what, ms_since(t0), ed.complex().faces.live_count(), edit_code_name(c));
  return c == EditCode::Ok;
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const std::string_view what = argc > 1 ? argv[1] : "cut";
  const int n = argc > 2 ? std::max(2, atoi(argv[2])) : 60;
  const bool bands = what == "bands", made = what == "made";
  const geom::Point<double> size = bands ? geom::Point<double>{100, 100, 1} : geom::Point<double>{4, 4, 4};
  Complex<double> k;
  if (!test::build_box(k, size, made ? n : 1, made ? n : 1)) {
    printf("build failed\n");
    return 1;
  }
  Journal<double> j;
  EditorOptions o{what == "splits" ? ValidateMode::Local : ValidateMode::OnCommit};
  o.verify_redo = false;
  Editor<double> ed(k, &j, nullptr, o);
  printf("%s %d\n", argc > 1 ? argv[1] : "cut", n);
  auto t0 = Clock::now();
  if (what == "planes") {
    EditCode c = EditCode::Ok;
    for (const int axis : {2, 0}) {
      for (int i = 1; i < n && c == EditCode::Ok; i++) {
        c = test::cut(ed, axis, {size[axis] * i / n});
      }
    }
    if (!step(ed, "cut plane by plane", c, t0)) {
      return 1;
    }
  }
  else if (!made) {
    if (!bands) {
      const EditCode c = test::cut(ed, 2, test::even_cuts(size[2], n));
      if (!step(ed, "first cut", c, t0)) {
        return 1;
      }
    }
    t0 = Clock::now();
    const EditCode c = test::cut(ed, 0, test::even_cuts(size[0], n));
    if (!step(ed, bands ? "bands" : "second cut", c, t0)) {
      return 1;
    }
  }
  if (!bands) {
    move_corners(ed, argc > 3 ? std::max(1, atoi(argv[3])) : 10);
  }
  return 0;
}
