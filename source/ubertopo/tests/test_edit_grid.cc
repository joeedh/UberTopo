/* The editor's grid of cells (editor_grid.h) while a mesh changes a lot: the
 * cell size follows the faces, and what the check for crossings finds doesn't
 * depend on it. test_face_grid.cc tests the grid itself. */

#include <cstdio>
#include <set>
#include <vector>

#include "support/cut_box.h"
#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_grid.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using test::cut;
using test::even_cuts;
using test::h;

namespace {

using Pt = geom::Point<double>;

struct Moves {
  std::vector<VertRef> verts;
  std::vector<Pt> to;
};

EditCode move(Editor<double> &ed, const Moves &m)
{
  return ed.set_positions(std::span<const VertRef>(m.verts.data(), m.verts.size()),
                          std::span<const Pt>(m.to.data(), m.to.size()));
}

double fresh_cell(const Complex<double> &k)
{
  FaceGrid g;
  g.build(k);
  return g.cell();
}

/* boxes of side 4 cut into 10 x 10 columns, whose faces have a side of 0.4 */
constexpr int kCuts = 10;
constexpr double kLargeCell = 4, kSmallCell = 0.5;

void test_cell_follows_cuts(ValidateMode mode)
{
  Complex<double> k;
  UT_CHECK(test::build_box(k, {4, 4, 4}, 1, 1));
  Journal<double> j;
  Editor<double> ed(k, &j, nullptr, {mode});
  UT_CHECK(ed.grid_cell() == kLargeCell);
  EXPECT_EDIT(ed, cut(ed, 2, even_cuts(4, kCuts)), EditCode::Ok);
  EXPECT_EDIT(ed, cut(ed, 0, even_cuts(4, kCuts)), EditCode::Ok);
  UT_CHECK(k.faces.live_count() == 2 * kCuts * kCuts + 4 * kCuts);
  UT_CHECK(fresh_cell(k) == kSmallCell && ed.grid_cell() == kSmallCell && ed.grid_consistent());
  /* so a face's surroundings hold a few faces, not a whole side of the box */
  FaceGrid g;
  g.build_with_cell(k, ed.grid_cell());
  size_t most = 0;
  k.faces.for_each_live([&](uint32_t f) {
    std::set<uint32_t> near_faces;
    g.query(g.face_rec(f)->box, [&](const FaceGrid::Entry &x) { near_faces.insert(x.elem); });
    most = std::max(most, near_faces.size());
  });
  UT_CHECK(most < 80);
  /* undo and redo only mark rows; the next check chooses the size again */
  const auto cut_hash = h(k);
  UT_CHECK(ed.undo() == EditCode::Ok && ed.undo() == EditCode::Ok && k.faces.live_count() == 6);
  UT_CHECK(ed.grid_cell() == kLargeCell && ed.grid_consistent());
  UT_CHECK(ed.redo() == EditCode::Ok && ed.redo() == EditCode::Ok && h(k) == cut_hash);
  UT_CHECK(ed.grid_cell() == kSmallCell && ed.grid_consistent());
}

/* one row of corners after the other is moved apart, so no edit touches many
 * of the faces, and in the end all of them are four times as large */
void test_cell_follows_small_edits()
{
  Complex<double> k;
  UT_CHECK(test::build_box(k, {4, 4, 4}, kCuts, kCuts));
  Journal<double> j;
  Editor<double> ed(k, &j, nullptr, {ValidateMode::OnCommit});
  UT_CHECK(ed.grid_cell() == kSmallCell);
  for (int i = kCuts; i > 0; i--) {
    Moves m;
    const double x = 4.0 * i / kCuts;
    k.verts.for_each_live([&](uint32_t v) {
      Pt p = k.pos(VertRef(v));
      if (p[0] == x) {
        p[0] *= 4;
        m.verts.push_back(VertRef(v));
        m.to.push_back(p);
      }
    });
    UT_CHECK(m.verts.size() == 2 * (kCuts + 1));
    EXPECT_EDIT(ed, move(ed, m), EditCode::Ok);
  }
  UT_CHECK(fresh_cell(k) == 4 * kSmallCell && ed.grid_cell() == 4 * kSmallCell && ed.grid_consistent());
}

bool same_issues(const ValidationReport &a, const ValidationReport &b)
{
  bool same = a.total == b.total && a.issues.size() == b.issues.size();
  for (int i = 0; same && i < a.issues.size(); i++) {
    const ValidationIssue &x = a.issues[i], &y = b.issues[i];
    same = x.code == y.code && x.kind == y.kind && x.index == y.index && x.other_face == y.other_face;
  }
  return same;
}

/* the check of every face through grids of very different cells: the same
 * issues in the same order */
void check_cell_sizes(const Complex<double> &k)
{
  ValidateFilter all;
  k.faces.for_each_live([&](uint32_t f) { all.faces.append(f); });
  ValidationReport first;
  const bool ok = validate(k, ValidateLevel::Global).ok();
  /* at 0.125, the strips at the ends of the box are entered by triangles, its
   * other faces by their boxes */
  for (const double cell : {kSmallCell, 0.125, 0.03125, 64.0}) {
    FaceGrid g;
    g.build_with_cell(k, cell);
    ValidationReport rep;
    validate_global_grid(k, rep, all, g);
    if (cell == kSmallCell) {
      first = rep;
    }
    UT_CHECK(rep.ok() == ok);
    UT_CHECK(same_issues(rep, first));
  }
}

/* A box cut into small faces beside a small one. Random moves of the small box,
 * through the sides of the large one too, and of corners within a side. Each is
 * accepted if and only if the unfiltered check accepts the moved mesh, and an
 * editor with a new grid reports the same issues. */
void test_random_moves()
{
  Complex<double> k;
  Builder<double> b;
  test::add_box(b, 1, {0, 0, 0}, {4, 4, 4}, 1, 1);
  test::add_box(b, 2, {6, 0, 5}, {1.3, 1.1, 1.7}, 1, 1);
  BuildReport br;
  RegionReport rr;
  UT_CHECK(b.build(k, br) && build_regions(k, rr));
  std::vector<VertRef> small_box;
  k.verts.for_each_live([&](uint32_t v) {
    if (k.pos(VertRef(v))[0] >= 6) {
      small_box.push_back(VertRef(v));
    }
  });
  UT_CHECK(small_box.size() == 8);
  Journal<double> j;
  const EditorOptions on_commit{ValidateMode::OnCommit};
  Editor<double> ed(k, &j, nullptr, on_commit);
  UT_CHECK(ed.grid_cell() == kLargeCell || ed.grid_cell() == kLargeCell / 2);
  EXPECT_EDIT(ed, cut(ed, 2, even_cuts(4, kCuts)), EditCode::Ok);
  EXPECT_EDIT(ed, cut(ed, 0, even_cuts(4, kCuts)), EditCode::Ok);
  std::vector<VertRef> side; /* corners inside the side y = 0 of the large box */
  k.verts.for_each_live([&](uint32_t v) {
    const Pt p = k.pos(VertRef(v));
    if (p[1] == 0 && p[0] > 0 && p[0] < 4 && p[2] > 0 && p[2] < 4) {
      side.push_back(VertRef(v));
    }
  });
  UT_CHECK(side.size() == (kCuts - 1) * (kCuts - 1));

  litestl::test::SplitMix64 r(41);
  const auto between = [&](double lo, double hi) { return lo + (hi - lo) * double(r.below(1 << 20)) / (1 << 20); };
  int accepted[2] = {0, 0}, refused[2] = {0, 0}, compared = 0;
  /* 200 rounds, so that each count below is well above 5 (on 2026-12-27: 57, 43, 51
   * and 18); with 70, the corners' refusals were 6 on Windows and 4 on Linux */
  for (int t = 0; t < 200; t++) {
    const int kind = t % 2;
    Moves m;
    if (kind == 0) {
      const Pt by = {between(-2, 5), between(-2, 5), between(-2, 5)}, from = k.pos(small_box[0]);
      for (const VertRef v : small_box) {
        const Pt p = k.pos(v);
        m.verts.push_back(v);
        m.to.push_back({p[0] - from[0] + by[0], p[1] - from[1] + by[1], p[2] - from[2] + by[2]});
      }
    }
    else {
      const double far = t % 4 == 1 ? 0.03 : 0.3;
      std::set<uint32_t> seen;
      for (int i = 0; i < 12; i++) {
        const VertRef v = side[r.below(side.size())];
        if (seen.insert(v.i).second) {
          const Pt p = k.pos(v);
          m.verts.push_back(v);
          m.to.push_back({p[0] + between(-far, far), 0, p[2] + between(-far, far)});
        }
      }
    }
    Complex<double> moved = k, again = k;
    Editor<double> unchecked(moved, nullptr, nullptr, {ValidateMode::None});
    const auto before = h(k);
    const EditCode c = move(ed, m), raw = move(unchecked, m);
    if (raw != EditCode::Ok) {
      UT_CHECK(c == raw && h(k) == before);
      continue;
    }
    const bool ok = validate(moved, ValidateLevel::Global).ok();
    UT_CHECK(c == (ok ? EditCode::Ok : EditCode::Invalid));
    (ok ? accepted : refused)[kind]++;
    if (!ok) {
      Editor<double> fresh(again, nullptr, nullptr, on_commit);
      UT_CHECK(move(fresh, m) == EditCode::Invalid);
      UT_CHECK(same_issues(ed.report().validation, fresh.report().validation));
      UT_CHECK(h(k) == before);
      if (compared++ < 10) {
        check_cell_sizes(moved);
      }
    }
    else {
      const auto after = h(k);
      UT_CHECK(ed.undo() == EditCode::Ok && h(k) == before);
      if (t % 3) {
        UT_CHECK(ed.redo() == EditCode::Ok && h(k) == after);
      }
    }
    UT_CHECK(ed.grid_cell() == kSmallCell && ed.grid_consistent());
  }
  UT_CHECK(accepted[0] > 5 && refused[0] > 5 && accepted[1] > 5 && refused[1] > 5);

  /* the check right after undoing and redoing the cuts, whose cells are of
   * other sizes: a move of the small box through a side is refused each time */
  Moves across, away;
  for (const VertRef v : small_box) {
    const Pt p = k.pos(v), from = k.pos(small_box[0]);
    across.verts.push_back(v);
    across.to.push_back({p[0] - from[0] + 2, p[1] - from[1], p[2] - from[2] + 2});
    away.verts.push_back(v);
    away.to.push_back({p[0] - from[0] + 10, p[1] - from[1], p[2] - from[2] + 2});
  }
  for (const Moves *m : {&across, &away}) {
    int steps = 0;
    while (ed.undo() == EditCode::Ok) {
      steps++;
    }
    UT_CHECK(k.faces.live_count() == 12);
    UT_CHECK(ed.begin() == EditCode::Ok);
    const EditCode want = m == &across ? EditCode::Invalid : EditCode::Ok;
    UT_CHECK(move(ed, *m) == EditCode::Ok);
    UT_CHECK(ed.commit() == want);
    if (m == &across) { /* refused, so the undone steps are still there */
      if (ed.depth()) {
        ed.rollback();
      }
      for (int i = 0; i < steps; i++) {
        UT_CHECK(ed.redo() == EditCode::Ok);
      }
      EXPECT_EDIT(ed, move(ed, across), EditCode::Invalid);
      UT_CHECK(ed.grid_cell() == kSmallCell && ed.grid_consistent());
    }
  }
  printf("moves: small box %d accepted, %d refused; corners %d accepted, %d refused\n", accepted[0], refused[0], accepted[1],
         refused[1]);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_cell_follows_cuts(ValidateMode::OnCommit);
  test_cell_follows_cuts(ValidateMode::Local);
  test_cell_follows_small_edits();
  test_random_moves();
  return ut_test_end();
}
