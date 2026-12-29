/* The mark face_flags::MayCross in the operators of ops/ and in the Booleans (plan 2026-12-28-crossing-sheets,
 * stage 2): which faces have it after a cut, an extrusion or a new face, and that a Boolean takes no operand whose
 * faces cross. The mark in the editor is in test_may_cross_edit. */

#include "ubertopo/csg/evaluate.h"
#include "ubertopo/ops/add_face.h"
#include "ubertopo/ops/bands.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/hole.h"
#include "ubertopo/ops/triangulate.h"
#include "ubertopo/shape/body/body_curves.h"

#include "support/crossing_sheets.h"
#include "ut_test.h"

#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Before;
using test::CrossingSheets;
using test::I3;
using test::NumberPairs;
using test::pid;
using test::pt;

namespace {

template <typename C> double number(C v)
{
  return geom::CoordTraits<C>::to_double(v);
}

using Sheets = CrossingSheets<double>;
using Ed = Editor<double>;

/** Two marked quads that cross along y = 8, and an unmarked one far away. */
template <geom::CoordType C> void crossed(CrossingSheets<C> &s)
{
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}});
  s.face(1, {{{4, 8, -8}, {12, 8, -8}, {12, 8, 8}, {4, 8, 8}}});
  s.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}}, false);
  s.build();
}

/** Whether exactly the faces with x < 50 have the mark. */
template <geom::CoordType C> bool marks_kept(const CrossingSheets<C> &s)
{
  bool ok = true;
  s.k.faces.for_each_live([&](uint32_t f) {
    const VertRef v = s.k.start_vert(s.k.first_coedge(s.k.first_loop(FaceRef(f))));
    const bool near = number(s.k.pos(v)[0]) < number(pt<C>({50, 0, 0})[0]);
    ok = ok && s.marked(FaceRef(f)) == near;
  });
  return ok;
}

/** Runs @p edit, and undo and redo. The mark is on the same faces throughout, and the crossing stays allowed. */
template <geom::CoordType C, typename F> void check_kept(uint32_t faces, F &&edit)
{
  CrossingSheets<C> s;
  crossed(s);
  Editor<C> ed(s.k, &s.j);
  const ident::PersistentId before = content_hash(s.k);
  edit(s, ed);
  UT_CHECK(s.k.faces.live_count() == faces && marks_kept(s) && s.valid());
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(marks_kept(s) && s.valid());
  const ident::PersistentId after = content_hash(s.k);
  while (s.j.undo_count() > 0) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  UT_CHECK(content_hash(s.k) == before && marks_kept(s));
  while (s.j.redo_count() > 0) {
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  }
  UT_CHECK(content_hash(s.k) == after && marks_kept(s));
}

template <geom::CoordType C> void test_bands()
{
  check_kept<C>(6, [](CrossingSheets<C> &s, Editor<C> &ed) {
    ops::BandCuts cuts;
    cuts.along[0] = 1;
    const auto x = [](int64_t at) { return number(pt<C>({at, 0, 0})[0]); };
    cuts.at = {x(8), x(108)};
    const std::vector<FaceRef> all = s.every_face();
    ops::CutBandsResult out;
    EXPECT_EDIT(ed, ops::cut_bands<C>(ed, all, cuts, out), EditCode::Ok);
  });
}

void test_cuts()
{
  check_kept<double>(6, [](Sheets &s, Ed &ed) {
    const std::vector<FaceRef> all = s.every_face();
    ops::TriangulateResult out;
    EXPECT_EDIT(ed, ops::triangulate<double>(ed, all, out), EditCode::Ok);
  });
  /* a hole that the other sheet passes through, and one beside it */
  for (const int64_t at : {6, 1}) {
    check_kept<double>(3, [&](Sheets &s, Ed &ed) {
      const I3 c[4] = {{at, at, 0}, {at, at + 2, 0}, {at + 2, at + 2, 0}, {at + 2, at, 0}};
      const geom::Point<double> hole[4] = {pt<double>(c[0]), pt<double>(c[1]), pt<double>(c[2]), pt<double>(c[3])};
      ops::HoleResult out;
      EXPECT_EDIT(ed, ops::cut_hole<double>(ed, s[0], hole, "hole", out), EditCode::Ok);
    });
  }
  /* a corner moved out of the plane: the face is split, and its pieces cross the other sheet */
  check_kept<double>(4, [](Sheets &s, Ed &ed) {
    const VertRef v[1] = {s.corner(0, {16, 16, 0})};
    const geom::Point<double> to[1] = {pt<double>({16, 16, 3})};
    ops::TriangulateResult out;
    EXPECT_EDIT(ed, ops::set_positions_split<double>(ed, v, to, out), EditCode::Ok);
  });
}

/** Two quads side by side at z = 0, the first at x < 8, and a sheet that crosses what stands on them. */
void side_by_side(Sheets &s, bool first, bool second)
{
  s.face(0, {{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}}, first);
  s.face(0, {{{8, 0, 0}, {16, 0, 0}, {16, 8, 0}, {8, 8, 0}}}, second);
  s.face(1, {{{-8, 2, 4}, {4, 2, 4}, {4, 6, 4}, {-8, 6, 4}}});  /* through the side at x = 0 */
  s.face(1, {{{12, 2, 4}, {24, 2, 4}, {24, 6, 4}, {12, 6, 4}}}); /* through the one at x = 16 */
  s.build();
}

/** Each side has the mark of the face it stands on, and with it may cross or not. */
void test_extrude()
{
  for (int marks = 0; marks < 4; marks++) {
    const bool first = marks & 1, second = marks & 2;
    Sheets s;
    side_by_side(s, first, second);
    Ed ed(s.k, &s.j);
    const Before<double> before(s.k, s.j);
    const std::vector<FaceRef> both = {s[0], s[1]};
    const ident::PersistentId root = pid(77, 5);
    const auto up = [](int64_t z) { return geom::to_double3<double>(pt<double>({0, 0, z})); };
    const double middle = pt<double>({8, 0, 0})[0];

    /* low enough not to reach the other sheets */
    ops::ExtrudeResult out;
    EXPECT_EDIT(ed, ops::extrude<double>(ed, both, up(2), root, out), EditCode::Ok);
    UT_CHECK(out.side_ids.size() == 6 && s.marked(s[0]) == first && s.marked(s[1]) == second);
    int sides[2] = {0, 0};
    s.k.faces.for_each_live([&](uint32_t f) {
      bool side = false;
      for (const ident::PersistentId &id : out.side_ids) {
        side = side || s.k.face_id(FaceRef(f)) == id;
      }
      if (side) {
        double x = 0;
        s.k.for_each_coedge(s.k.first_loop(FaceRef(f)), [&](CoedgeRef c) { x += s.k.pos(s.k.start_vert(c))[0] / 4; });
        sides[x > middle]++;
        UT_CHECK(s.marked(FaceRef(f)) == (x > middle ? second : first));
      }
    });
    UT_CHECK(sides[0] == 3 && sides[1] == 3 && s.valid());
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    UT_CHECK(content_hash(s.k) == before.content);

    /* through them */
    const EditCode c = ops::extrude<double>(ed, both, up(8), root, out);
    UT_CHECK(c == (first && second ? EditCode::Ok : EditCode::Invalid));
    if (c == EditCode::Ok) {
      EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
      UT_CHECK(s.valid());
    }
    else {
      const ValidationReport &rep = ed.report().validation;
      UT_CHECK(rep.total == uint32_t(!first) + uint32_t(!second) && rep.issues[0].crossing.bound_nothing);
      UT_CHECK(rep.issues[0].crossing.marked != rep.issues[0].crossing.other_marked);
      UT_CHECK(content_hash(s.k) == before.content);
    }
  }
}

/** A new face never has the mark, so it may not cross. One that closes a crossed box is refused by the regions. */
void test_add_face()
{
  for (const bool through : {false, true}) {
    Sheets s;
    s.box(0, {0, 0, 0}, {16, 16, 16}, true, 5);
    s.face(1, {{{-8, 4, 4}, {through ? 24 : 8, 4, 4}, {through ? 24 : 8, 12, 4}, {-8, 12, 4}}});
    s.build();
    Ed ed(s.k, &s.j);
    const Before<double> before(s.k, s.j);
    const VertRef rim[4] = {s.corner(0, {16, 0, 0}), s.corner(0, {16, 16, 0}), s.corner(0, {16, 16, 16}),
                            s.corner(0, {16, 0, 16})};
    const uint32_t size[1] = {4};
    ops::AddFaceResult out;
    if (through) {
      EXPECT_EDIT(ed, ops::add_face<double>(ed, rim, size, "lid", out), EditCode::Invalid);
      UT_CHECK(ed.report().validation.total == 1 && Before<double>(s.k, s.j) == before);
      continue;
    }
    EXPECT_EDIT(ed, ops::add_face<double>(ed, rim, size, "lid", out), EditCode::Ok);
    s.k.faces.for_each_live(
        [&](uint32_t f) { UT_CHECK(s.marked(FaceRef(f)) == (s.k.face_id(FaceRef(f)) != out.face)); });
    UT_CHECK(s.valid()); /* the lid itself crosses nothing, and no region is known yet */
    const Before<double> closed(s.k, s.j);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Invalid);
    UT_CHECK((s.pairs(ed.report().validation) == NumberPairs{{4, 5}}) && Before<double>(s.k, s.j) == closed);
    UT_CHECK(ed.report().validation.issues[0].crossing.now_solid);
  }
}

/* ---- Booleans ---- */

using csg::CsgCode;

csg::CsgLeaf leaf(ident::PersistentId operand)
{
  csg::CsgLeaf l;
  l.operand = operand;
  l.thin = true;
  return l;
}

/** A box and two marked sheets beside it, which cross or don't, less another box. */
void test_boolean()
{
  using L = geom::Lattice;
  for (const bool cross : {false, true}) {
    CrossingSheets<L> s, tool;
    s.box(0, {0, 0, 0}, {16, 16, 16}, true);
    s.face(1, {{{32, 0, 0}, {48, 0, 0}, {48, 16, 0}, {32, 16, 0}}});
    const int64_t low = cross ? -8 : 1;
    s.face(2, {{{36, 4, low}, {44, 4, low}, {44, 4, 8}, {36, 4, 8}}});
    tool.box(0, {8, 8, 8}, {24, 24, 24}, true);
    UT_CHECK(s.build() && tool.build() && s.valid());
    csg::OperandStore store;
    const ident::PersistentId a = store.add(std::move(s.k)), b = store.add(std::move(tool.k));
    UT_CHECK(store.is_valid(a) == !cross && store.is_valid(b));
    for (const bool second : {false, true}) {
      csg::CsgTree t;
      UT_CHECK(t.add_op(pid(1), ident::kNoId, second ? csg::Op::Union : csg::Op::Difference) == CsgCode::Ok);
      UT_CHECK(t.add_leaf(pid(2), pid(1), leaf(second ? b : a)) == CsgCode::Ok);
      UT_CHECK(t.add_leaf(pid(3), pid(1), leaf(second ? a : b)) == CsgCode::Ok);
      Complex<L> out;
      csg::BoolReport rep;
      const CsgCode c = csg::evaluate(t, store, {}, out, rep);
      UT_CHECK(c == (cross ? CsgCode::BadOperand : CsgCode::Ok));
      if (cross) {
        UT_CHECK(rep.node == pid(second ? 3 : 2) && out.faces.live_count() == 0);
      }
      else {
        UT_CHECK(validate(out, ValidateLevel::Global, CrossingRule::Never).ok() && out.faces.live_count() > 8);
        /* the result's faces have no mark (csg/output.cc keeps only two other flags) */
        out.faces.for_each_live([&](uint32_t f) { UT_CHECK(!(out.face_flags(FaceRef(f)) & face_flags::MayCross)); });
      }
    }
  }
}

/** The full check of a body refuses what the marks allow, too. A body made from a shape never has one. */
void test_body()
{
  using L = geom::Lattice;
  for (const bool cross : {false, true}) {
    CrossingSheets<L> s;
    s.face(1, {{{32, 0, 0}, {48, 0, 0}, {48, 16, 0}, {32, 16, 0}}});
    const int64_t low = cross ? -8 : 1;
    s.face(2, {{{36, 4, low}, {44, 4, low}, {44, 4, 8}, {36, 4, 8}}});
    UT_CHECK(s.build() && s.valid());
    shape::Body body;
    body.k = std::move(s.k);
    shape::BodyIssue issue;
    const bool ok = shape::check_body(body, issue);
    UT_CHECK(ok == !cross);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_bands<double>();
  test_bands<float>();
  test_bands<geom::Lattice>();
  test_cuts();
  test_extrude();
  test_add_face();
  test_boolean();
  test_body();
  return ut_test_end();
}
