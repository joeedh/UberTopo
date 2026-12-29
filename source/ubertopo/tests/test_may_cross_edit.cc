/* The mark face_flags::MayCross in the editor (plan 2026-12-28-crossing-sheets, stage 2): setting it and taking it away,
 * what the edits of topo/ do with it, undo, redo and files, and the check of rebuild_regions for sheets that came to
 * enclose a solid. The operators of ops/ and the Booleans are in test_may_cross_ops. */

#include "ubertopo/topo/edit/edit_occupancy.h"
#include "ubertopo/topo/edit/report_element.h"

#include "support/crossing_sheets.h"
#include "support/curve_fixture.h"
#include "ut_test.h"

#include <cstring>
#include <string_view>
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

constexpr ValidateMode kModes[] = {ValidateMode::Full, ValidateMode::Local, ValidateMode::OnCommit};

template <geom::CoordType C> geom::Point<C> at(const I3 &p)
{
  return pt<C>(p);
}

/** Two quads that cross, and one far away. */
template <geom::CoordType C> CrossingSheets<C> two_quads(bool first, bool second)
{
  CrossingSheets<C> s;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, first);
  s.face(1, {{{4, 4, -8}, {12, 4, -8}, {12, 4, 8}, {4, 4, 8}}}, second);
  s.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}}, false);
  s.build();
  return s;
}

/** Whether @p ed refused with exactly these pairs, and both faces are named. */
template <geom::CoordType C>
void check_refused(CrossingSheets<C> &s, Editor<C> &ed, EditCode c, const NumberPairs &want, bool now_solid, int line)
{
  const EditReport &rep = ed.report();
  const NumberPairs got = s.pairs(rep.validation);
  const CrossedFaces named = crossed_faces(s.k, rep);
  bool ok = c == EditCode::Invalid && rep.code == EditCode::Invalid && got == want && rep.validation.total == want.size();
  ok = ok && named.id != ident::kNoId && named.other != ident::kNoId && named.note.now_solid == now_solid;
  ok = ok && (!now_solid || (rep.detail && std::strstr(rep.detail, "now enclose a solid")));
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "  line %d: %s, %zu pairs, not %zu\n", line, edit_code_name(c), got.size(), want.size());
  }
}
#define CHECK_REFUSED(s, ed, call, pairs, now_solid)                                                                   \
  do {                                                                                                                 \
    const EditCode code_ = (call);                                                                                     \
    check_refused(s, ed, code_, pairs, now_solid, __LINE__);                                                           \
  } while (0)

/* ---- set_may_cross ---- */

template <geom::CoordType C> void test_set()
{
  for (const ValidateMode mode : kModes) {
    CrossingSheets<C> s = two_quads<C>(true, true);
    Editor<C> ed(s.k, &s.j);
    ed.options().validate = mode;
    const Before<C> before(s.k, s.j);
    const FaceRef a = s[0], b = s[1], c = s[2];

    /* taken away while they cross: from one, from both, and as part of a longer list */
    const FaceRef one[1] = {a}, two[2] = {b, a}, all[3] = {c, a, b};
    CHECK_REFUSED(s, ed, ed.set_may_cross(one, false), (NumberPairs{{0, 1}}), false);
    UT_CHECK(ed.report().validation.issues[0].crossing.bound_nothing);
    UT_CHECK(ed.report().validation.issues[0].crossing.marked != ed.report().validation.issues[0].crossing.other_marked);
    CHECK_REFUSED(s, ed, ed.set_may_cross(two, false), (NumberPairs{{0, 1}}), false);
    CHECK_REFUSED(s, ed, ed.set_may_cross(all, false), (NumberPairs{{0, 1}}), false);
    UT_CHECK(Before<C>(s.k, s.j) == before);

    /* nothing to do */
    EXPECT_EDIT(ed, ed.set_may_cross(two, true), EditCode::Ok);
    const FaceRef far_one[1] = {c};
    EXPECT_EDIT(ed, ed.set_may_cross(far_one, false), EditCode::Ok);
    UT_CHECK(Before<C>(s.k, s.j) == before);

    /* wrong lists */
    EXPECT_EDIT(ed, ed.set_may_cross({}, true), EditCode::BadArgument);
    const FaceRef dead[2] = {c, FaceRef(s.k.faces.capacity() + 3)};
    EXPECT_EDIT(ed, ed.set_may_cross(dead, true), EditCode::DeadElement);
    UT_CHECK(ed.report().index == dead[1].i && ed.report().kind == ident::ElemKind::Face);
    UT_CHECK(Before<C>(s.k, s.j) == before && !s.marked(c));

    /* one step for the whole list, with a face in it twice */
    const FaceRef twice[4] = {c, a, c, b};
    EXPECT_EDIT(ed, ed.set_may_cross(twice, true), EditCode::Ok);
    const ident::PersistentId marked = content_hash(s.k);
    UT_CHECK(s.marked(c) && s.j.undo_count() == before.undo + 1 && marked != before.content);
    UT_CHECK(s.k.regions_dirty == before.regions_dirty);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    UT_CHECK(content_hash(s.k) == before.content && !s.marked(c));
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    UT_CHECK(content_hash(s.k) == marked);
    EXPECT_EDIT(ed, ed.set_may_cross(far_one, false), EditCode::Ok);
    UT_CHECK(content_hash(s.k) == before.content); /* the mark leaves nothing behind */
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);

    /* moved apart, it can be taken away */
    const VertRef vs[4] = {s.corner(1, {4, 4, -8}), s.corner(1, {12, 4, -8}), s.corner(1, {12, 4, 8}), s.corner(1, {4, 4, 8})};
    const geom::Point<C> up[4] = {at<C>({4, 4, 1}), at<C>({12, 4, 1}), at<C>({12, 4, 9}), at<C>({4, 4, 9})};
    EXPECT_EDIT(ed, ed.set_positions(vs, up), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_may_cross(two, false), EditCode::Ok);
    UT_CHECK(!s.marked(a) && !s.marked(b));
    /* and then they may not cross again */
    const geom::Point<C> back[4] = {at<C>({4, 4, -8}), at<C>({12, 4, -8}), at<C>({12, 4, 8}), at<C>({4, 4, 8})};
    CHECK_REFUSED(s, ed, ed.set_positions(vs, back), (NumberPairs{{0, 1}}), false);
    for (int i = 0; i < 2; i++) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
    UT_CHECK(content_hash(s.k) == before.content);
    for (int i = 0; i < 2; i++) {
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    }
    UT_CHECK(!s.marked(a) && !s.marked(b));
  }
}

/** The mark and the crossing in one transaction, in both orders. */
template <geom::CoordType C> void test_in_transactions()
{
  const NumberPairs crossed = {{0, 1}};
  CrossingSheets<C> s = two_quads<C>(true, true);
  Editor<C> ed(s.k, &s.j);
  ed.options().validate = ValidateMode::OnCommit;
  const Before<C> before(s.k, s.j);
  const FaceRef both[2] = {s[0], s[1]};
  const VertRef v = s.corner(1, {4, 4, -8});
  const VertRef low[2] = {v, s.corner(1, {12, 4, -8})};
  const geom::Point<C> up[2] = {at<C>({4, 4, 1}), at<C>({12, 4, 1})};
  /* taken away first, and moved apart before the commit */
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_may_cross(both, false), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_positions(low, up), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  UT_CHECK(s.valid());
  /* moved together first, and marked before the commit */
  const geom::Point<C> down[2] = {at<C>({4, 4, -8}), at<C>({12, 4, -8})};
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_positions(low, down), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_may_cross(both, true), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(content_hash(s.k) == before.content && s.valid());
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  /* the same, with the mark rolled back in an inner transaction */
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  const Before<C> apart(s.k, s.j);
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_positions(low, down), EditCode::Ok);
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_may_cross(both, true), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
  CHECK_REFUSED(s, ed, ed.commit(), crossed, false);
  UT_CHECK(content_hash(s.k) == apart.content && s.k.regions_dirty == apart.regions_dirty);
}

/** On a face that bounds a solid the mark does nothing, until the solid is opened. */
template <geom::CoordType C> void test_on_a_solid()
{
  for (const ValidateMode mode : kModes) {
    CrossingSheets<C> s;
    s.box(0, {0, 0, 0}, {16, 16, 16}, false);
    s.face(1, {{{24, 4, 4}, {40, 4, 4}, {40, 12, 4}, {24, 12, 4}}});
    s.build();
    Editor<C> ed(s.k, &s.j);
    ed.options().validate = mode;
    const std::vector<FaceRef> all = s.every_face();
    EXPECT_EDIT(ed, ed.set_may_cross(all, true), EditCode::Ok);
    UT_CHECK(s.marked(s[5]) && s.valid());
    const VertRef vs[2] = {s.corner(1, {24, 4, 4}), s.corner(1, {24, 12, 4})};
    const geom::Point<C> in[2] = {at<C>({8, 4, 4}), at<C>({8, 12, 4})};
    const Before<C> before(s.k, s.j);
    const NumberPairs wall = {{5, 6}};
    CHECK_REFUSED(s, ed, ed.set_positions(vs, in), wall, false);
    const CrossingNote note = ed.report().validation.issues[0].crossing;
    UT_CHECK(!note.bound_nothing && note.marked && note.other_marked);
    UT_CHECK(Before<C>(s.k, s.j) == before);
    /* without the lid: only once the regions say so */
    EXPECT_EDIT(ed, ed.kill_face(s[1]), EditCode::Ok);
    CHECK_REFUSED(s, ed, ed.set_positions(vs, in), wall, false);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_positions(vs, in), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    UT_CHECK(s.valid());
    /* undo goes back to a lid with nothing through the wall */
    while (s.j.undo_count() > before.undo) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
    UT_CHECK(content_hash(s.k) == before.content && s.valid());
    while (s.j.redo_count() > 0) {
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    }
    UT_CHECK(s.valid() && s.k.region(s[5], 0) == s.k.region(s[5], 1));
  }
}

/* ---- sheets that come to enclose a solid ---- */

template <geom::CoordType C>
EditCode add_face(Editor<C> &ed, const std::vector<VertRef> &loop, uint8_t flags, FaceRef *out = nullptr)
{
  const uint32_t n[1] = {uint32_t(loop.size())};
  return ed.make_face(loop, n, pid(4711, 5), flags, {}, {}, out);
}

template <geom::CoordType C> void test_closing(ValidateMode mode, int64_t order)
{
  const uint8_t kMark = face_flags::MayCross;
  /* a box without its lid, and a sheet through its wall +x (4 after the lid is left out) and through the lid's place */
  for (const bool through_lid : {false, true}) {
    for (const uint8_t mark : {uint8_t(0), kMark}) {
      CrossingSheets<C> s(order);
      s.box(0, {0, 0, 0}, {16, 16, 16}, true, 1);
      if (through_lid) {
        s.face(1, {{{4, 4, 8}, {12, 4, 8}, {12, 4, 24}, {4, 4, 24}}});
      }
      else {
        s.face(1, {{{8, 4, 4}, {24, 4, 4}, {24, 12, 4}, {8, 12, 4}}});
      }
      s.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}});
      if (!s.build()) {
        continue;
      }
      Editor<C> ed(s.k, &s.j);
      ed.options().validate = mode;
      UT_CHECK(s.valid());
      const Before<C> open(s.k, s.j);
      const std::vector<VertRef> rim = {s.corner(0, {0, 0, 16}), s.corner(0, {16, 0, 16}), s.corner(0, {16, 16, 16}), s.corner(0, {0, 16, 16})};
      FaceRef lid;
      if (through_lid && mark == 0) { /* refused at once */
        const EditCode c = add_face(ed, rim, mark);
        const EditReport rep = ed.report();
        UT_CHECK(c == EditCode::Invalid && s.pairs(rep.validation).size() == 1);
        const CrossingNote note = rep.validation.issues[0].crossing;
        UT_CHECK(note.bound_nothing && note.marked != note.other_marked && !note.now_solid);
        UT_CHECK(Before<C>(s.k, s.j) == open);
        continue;
      }
      EXPECT_EDIT(ed, add_face(ed, rim, mark, &lid), EditCode::Ok);
      const Before<C> closed(s.k, s.j);
      /* the lid is face -1. Twice: a refusal leaves nothing that hides the next one */
      const NumberPairs want = through_lid ? NumberPairs{{-1, 5}} : NumberPairs{{4, 5}};
      for (int i = 0; i < 2; i++) {
        CHECK_REFUSED(s, ed, ed.rebuild_regions(), want, true);
        UT_CHECK(Before<C>(s.k, s.j) == closed && s.k.region(lid, 0).i == NONE);
      }
      UT_CHECK(ed.report().detail == std::string_view("The faces now enclose a solid, so they may no longer cross. "
                                                      "An earlier move may have caused this."));
      const CrossedFaces named = crossed_faces(s.k, ed.report());
      const ident::PersistentId wall = s.k.face_id(through_lid ? lid : s[4]), card = s.k.face_id(s[5]);
      UT_CHECK((named.id == wall && named.other == card) || (named.id == card && named.other == wall));
      UT_CHECK(!named.note.bound_nothing && named.note.marked && named.note.other_marked);
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
      UT_CHECK(content_hash(s.k) == open.content && test::complex_hash(s.k) == open.whole);
      /* it goes with the sheet out of the way. The mark stays, and does nothing */
      std::vector<VertRef> corners;
      std::vector<geom::Point<C>> away;
      s.k.for_each_loop(s[5], [&](LoopRef l) {
        s.k.for_each_coedge(l, [&](CoedgeRef c) {
          corners.push_back(s.k.start_vert(c));
          away.push_back(s.k.pos(corners.back()) + at<C>({0, 40, 0}));
        });
      });
      EXPECT_EDIT(ed, ed.set_positions(corners, away), EditCode::Ok);
      EXPECT_EDIT(ed, add_face(ed, rim, mark), EditCode::Ok);
      EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
      UT_CHECK(s.k.region(s[4], 0) != s.k.region(s[4], 1) && s.marked(s[4]) && s.valid());
    }
  }
}

/** A tube whose end turns back through its own wall; closing both ends makes it a solid that crosses itself. */
template <geom::CoordType C> void test_tube(ValidateMode mode, int64_t order)
{
  CrossingSheets<C> s(order);
  /* the outline crosses itself between its first and fourth side: a 5-gon of walls along z, open at the ends */
  const I3 o[5] = {{0, 0, 0}, {32, 0, 0}, {32, 16, 0}, {16, -4, 0}, {0, 16, 0}};
  for (int i = 0; i < 5; i++) {
    const I3 a = o[i], b = o[(i + 1) % 5];
    s.face(0, {{a, b, {b[0], b[1], 8}, {a[0], a[1], 8}}});
  }
  /* the ends meet in points, since their outline would cross itself */
  for (int i = 0; i < 5; i++) {
    const I3 a = o[i], b = o[(i + 1) % 5];
    s.face(0, {{b, a, {8, 40, -40}}});
    if (i < 4) {
      s.face(0, {{{a[0], a[1], 8}, {b[0], b[1], 8}, {8, 40, 48}}});
    }
  }
  if (!s.build()) {
    return;
  }
  Editor<C> ed(s.k, &s.j);
  ed.options().validate = mode;
  UT_CHECK(s.valid());
  const Before<C> open(s.k, s.j);
  const std::vector<VertRef> last = {s.corner(0, {0, 16, 8}), s.corner(0, {0, 0, 8}), s.corner(0, {8, 40, 48})};
  EXPECT_EDIT(ed, add_face(ed, last, face_flags::MayCross), EditCode::Ok);
  const Before<C> closed(s.k, s.j);
  const EditCode c = ed.rebuild_regions();
  UT_CHECK(c == EditCode::Invalid && Before<C>(s.k, s.j) == closed);
  const ValidationReport rep = ed.report().validation, never = validate(s.k, ValidateLevel::Global, CrossingRule::Never);
  UT_CHECK(s.pairs(rep) == s.pairs(never) && rep.total == never.total && rep.total > 1);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(s.k) == open.content);
}

/** A box, and a band from its left top edge through the wall and back to the right top edge. The lid leaves a way from
 * inside to outside along the band, so it encloses nothing, until the band is lifted out. */
template <geom::CoordType C> void test_band(ValidateMode mode, int64_t order)
{
  CrossingSheets<C> s(order);
  const std::vector<I3> left = {{0, 0, 0}, {0, 0, 16}, {0, 4, 16}, {0, 12, 16}, {0, 16, 16}, {0, 16, 0}};
  const std::vector<I3> right = {{16, 0, 0}, {16, 16, 0}, {16, 16, 16}, {16, 12, 16}, {16, 4, 16}, {16, 0, 16}};
  s.face(0, {left});
  s.face(0, {right});
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 0, 16}, {0, 0, 16}}});
  s.face(0, {{{0, 16, 0}, {0, 16, 16}, {16, 16, 16}, {16, 16, 0}}});
  s.face(0, {{{0, 0, 0}, {0, 16, 0}, {16, 16, 0}, {16, 0, 0}}});
  s.face(0, {{{0, 4, 16}, {0, 12, 16}, {32, 12, 12}, {32, 4, 12}}});
  s.face(0, {{{32, 4, 12}, {32, 12, 12}, {16, 12, 16}, {16, 4, 16}}});
  s.face(1, {{{4, -4, 4}, {8, -4, 4}, {8, 4, 4}, {4, 4, 4}}}); /* 7: a leaf through the wall y = 0 */
  s.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}});
  if (!s.build()) {
    return;
  }
  Editor<C> ed(s.k, &s.j);
  ed.options().validate = mode;
  UT_CHECK(s.valid());
  std::vector<VertRef> rim;
  for (const I3 &p : {I3{0, 0, 16}, I3{16, 0, 16}, I3{16, 4, 16}, I3{16, 12, 16}, I3{16, 16, 16}, I3{0, 16, 16}, I3{0, 12, 16}, I3{0, 4, 16}}) {
    rim.push_back(s.corner(0, p));
  }
  FaceRef lid;
  EXPECT_EDIT(ed, add_face(ed, rim, face_flags::MayCross, &lid), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(s.valid() && s.k.region(lid, 0) == s.k.region(lid, 1) && s.k.region(s[1], 0) == s.k.region(s[1], 1));
  UT_CHECK(s.pairs(validate(s.k, ValidateLevel::Global, CrossingRule::Never)) == (NumberPairs{{1, 5}, {2, 7}}));

  /* the move crosses nothing new, and turns the box into a solid with a leaf through its wall */
  const Before<C> before(s.k, s.j);
  const VertRef outer[2] = {s.corner(0, {32, 4, 12}), s.corner(0, {32, 12, 12})};
  const geom::Point<C> lifted[2] = {at<C>({32, 4, 36}), at<C>({32, 12, 36})};
  EXPECT_EDIT(ed, ed.set_positions(outer, lifted), EditCode::Ok);
  const Before<C> moved(s.k, s.j);
  CHECK_REFUSED(s, ed, ed.rebuild_regions(), (NumberPairs{{2, 7}}), true);
  UT_CHECK(Before<C>(s.k, s.j) == moved);
  /* so the next edit that needs the regions is refused, wherever it is */
  EXPECT_EDIT(ed, ed.flip_face(s[8]), EditCode::Ok);
  CHECK_REFUSED(s, ed, ed.rebuild_regions(), (NumberPairs{{2, 7}}), true);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(Before<C>(s.k, s.j).content == moved.content);
  /* and goes on once the leaf is out, or the move is undone */
  const VertRef tip[2] = {s.corner(1, {8, 4, 4}), s.corner(1, {4, 4, 4})};
  const geom::Point<C> out[2] = {at<C>({8, -1, 4}), at<C>({4, -1, 4})};
  EXPECT_EDIT(ed, ed.set_positions(tip, out), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(s.valid() && s.k.region(lid, 0) != s.k.region(lid, 1));
  for (int i = 0; i < 3; i++) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  UT_CHECK(content_hash(s.k) == before.content);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
}

/** Without validation nothing is refused, and validate() says what is wrong afterwards. */
template <geom::CoordType C> void test_unchecked()
{
  CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, true, 1);
  s.face(1, {{{8, 4, 4}, {24, 4, 4}, {24, 12, 4}, {8, 12, 4}}});
  s.build();
  Editor<C> ed(s.k, &s.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, add_face(ed, {s.corner(0, {0, 0, 16}), s.corner(0, {16, 0, 16}), s.corner(0, {16, 16, 16}), s.corner(0, {0, 16, 16})}, 0),
              EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  const ValidationReport rep = validate(s.k, ValidateLevel::Global);
  UT_CHECK(s.pairs(rep) == (NumberPairs{{4, 5}}) && !rep.issues[0].crossing.now_solid);
}

/* ---- what edits do with the mark ---- */

/** Runs @p edit, which changes one sheet, with the mark on all faces and on none, and looks at the faces afterwards. */
template <geom::CoordType C, typename F> void with_and_without(F &&edit)
{
  for (const bool marked : {true, false}) {
    CrossingSheets<C> s;
    s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, marked);
    s.face(0, {{{16, 0, 0}, {32, 0, 0}, {32, 16, 0}, {16, 16, 0}}}, marked);
    if (marked) {
      s.face(1, {{{1, 7, -8}, {31, 7, -8}, {31, 7, 8}, {1, 7, 8}}});
    }
    if (!s.build()) {
      return;
    }
    Editor<C> ed(s.k, &s.j);
    ed.options().validate = ValidateMode::OnCommit;
    const ident::PersistentId before = content_hash(s.k);
    const uint32_t steps = s.j.undo_count();
    edit(s, ed);
    const auto all = [&] {
      bool ok = true;
      s.k.faces.for_each_live([&](uint32_t f) { ok = ok && s.marked(FaceRef(f)) == marked; });
      return ok;
    };
    UT_CHECK(all() && s.valid());
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.compact(), EditCode::Ok);
    UT_CHECK(all() && s.valid());
    const ident::PersistentId after = content_hash(s.k);

    /* a file keeps it */
    litestl::io::ByteWriter w;
    topo::write(s.k, w);
    litestl::io::ByteReader r(w.bytes.data(), size_t(w.bytes.size()));
    Complex<C> read;
    UT_CHECK(topo::read(read, r) && content_hash(read) == after);
    read.faces.for_each_live([&](uint32_t f) { UT_CHECK(bool(read.face_flags(FaceRef(f)) & face_flags::MayCross) == marked); });
    UT_CHECK(validate(read, ValidateLevel::Global).ok());

    while (s.j.undo_count() > steps) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
    UT_CHECK(all() && content_hash(s.k) == before);
    while (s.j.redo_count() > 0) {
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    }
    UT_CHECK(all() && content_hash(s.k) == after);
  }
}

template <geom::CoordType C> void test_kept()
{
  using S = CrossingSheets<C>;
  using E = Editor<C>;
  const I3 a = {0, 0, 0}, b = {16, 0, 0}, c = {16, 16, 0}, d = {0, 16, 0};
  with_and_without<C>([&](S &s, E &ed) { /* split and joined, and split again */
    const FaceRef f = s[0]; /* keeps its row, not its id */
    FaceRef other;
    EdgeRef chord;
    EXPECT_EDIT(ed, ed.split_face(f, s.corner(0, a), s.corner(0, c), &other, &chord), EditCode::Ok);
    UT_CHECK(s.marked(other) == s.marked(f));
    EXPECT_EDIT(ed, ed.join_faces(chord, &other), EditCode::Ok);
    EXPECT_EDIT(ed, ed.split_face(other, s.corner(0, b), s.corner(0, d)), EditCode::Ok);
  });
  with_and_without<C>([&](S &s, E &ed) { /* two faces of the sheet joined */
    EXPECT_EDIT(ed, ed.join_faces(s.edge(s.corner(0, b), s.corner(0, c))), EditCode::Ok);
  });
  with_and_without<C>([&](S &s, E &ed) { /* turned round, and an edge cut */
    EXPECT_EDIT(ed, ed.flip_face(s[0]), EditCode::Ok);
    EXPECT_EDIT(ed, ed.flip_face(s[1]), EditCode::Ok);
    EXPECT_EDIT(ed, ed.split_edge(s.edge(s.corner(0, a), s.corner(0, b)), at<C>({8, 0, 0})), EditCode::Ok);
  });
  for (const bool hole : {true, false}) {
    with_and_without<C>([&](S &s, E &ed) { /* a square drawn on the face: a face of its own, or a hole */
      VertRef v[4];
      EdgeRef e[4];
      const I3 at_[4] = {{4, 4, 0}, {12, 4, 0}, {12, 12, 0}, {4, 12, 0}};
      EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
      for (int i = 0; i < 4; i++) {
        EXPECT_EDIT(ed, ed.make_vertex(at<C>(at_[i]), pid(uint64_t(i + 1), 9), &v[i]), EditCode::Ok);
        EXPECT_EDIT(ed, ed.embed_vertex(v[i], EmbedTarget::face(s[0])), EditCode::Ok);
      }
      for (int i = 0; i < 4; i++) {
        EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4], {}, &e[i], EmbedTarget::face(s[0])), EditCode::Ok);
      }
      FaceRef other;
      const EditCode code = hole ? ed.add_hole(s[0], e) : ed.imprint(s[0], e, &other);
      EXPECT_EDIT(ed, code, EditCode::Ok);
      EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
    });
  }
}

/** A face with the mark isn't joined to one without, like faces that differ in other flags. */
template <geom::CoordType C> void test_join_differs()
{
  CrossingSheets<C> s;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, true);
  s.face(0, {{{16, 0, 0}, {32, 0, 0}, {32, 16, 0}, {16, 16, 0}}}, false);
  s.build();
  Editor<C> ed(s.k, &s.j);
  const Before<C> before(s.k, s.j);
  const EdgeRef e = s.edge(s.corner(0, {16, 0, 0}), s.corner(0, {16, 16, 0}));
  const EditCode c = ed.join_faces(e);
  UT_CHECK(c != EditCode::Ok && Before<C>(s.k, s.j) == before);
  const FaceRef one[1] = {s[1]};
  EXPECT_EDIT(ed, ed.set_may_cross(one, true), EditCode::Ok);
  EXPECT_EDIT(ed, ed.join_faces(e), EditCode::Ok);
}

/* ---- drags ---- */

/** Many small moves in one open transaction, each undone before the next, as an interactive command makes them. The
 * regions stay those from before it. */
template <geom::CoordType C> void test_drag()
{
  CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, true, 1);                                    /* 0 to 4, open */
  s.box(1, {40, 0, 0}, {56, 16, 16}, true);                                      /* 5 to 10, closed: 9 is its wall -x */
  s.face(2, {{{20, 4, 4}, {36, 4, 4}, {36, 12, 4}, {20, 12, 4}}});               /* 11 */
  if (!s.build()) {
    return;
  }
  Editor<C> ed(s.k, &s.j);
  for (const ValidateMode mode : {ValidateMode::Local, ValidateMode::OnCommit}) {
    ed.options().validate = mode;
    const Before<C> before(s.k, s.j);
    const VertRef vs[4] = {s.corner(2, {20, 4, 4}), s.corner(2, {36, 4, 4}), s.corner(2, {36, 12, 4}), s.corner(2, {20, 12, 4})};
    const auto shifted = [&](int64_t x) {
      return std::vector<geom::Point<C>>{at<C>({20 + x, 4, 4}), at<C>({36 + x, 4, 4}), at<C>({36 + x, 12, 4}), at<C>({20 + x, 12, 4})};
    };
    for (const bool cancel : {true, false}) {
      EXPECT_EDIT(ed, ed.begin("drag"), EditCode::Ok);
      for (const int64_t x : {-2, -8, -14, 2, 8, -10}) { /* into the open box, and into the closed one */
        EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
        const EditCode moved = ed.set_positions(vs, shifted(x));
        UT_CHECK(moved == (x == 8 && mode == ValidateMode::Local ? EditCode::Invalid : EditCode::Ok));
        EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
      }
      EXPECT_EDIT(ed, ed.set_positions(vs, shifted(mode == ValidateMode::Local ? -10 : cancel ? 8 : -10)), EditCode::Ok);
      if (cancel) {
        EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
        UT_CHECK(Before<C>(s.k, s.j) == before);
      }
      else {
        EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
        EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
        UT_CHECK(s.valid());
        EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
        EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
        UT_CHECK(content_hash(s.k) == before.content);
      }
    }
    /* a drag that ends in the closed box is refused as a whole */
    if (mode == ValidateMode::OnCommit) {
      EXPECT_EDIT(ed, ed.begin("drag"), EditCode::Ok);
      EXPECT_EDIT(ed, ed.set_positions(vs, shifted(8)), EditCode::Ok);
      CHECK_REFUSED(s, ed, ed.commit(), (NumberPairs{{9, 11}}), false);
      UT_CHECK(content_hash(s.k) == before.content);
    }
  }
}

/* ---- odd shapes ---- */

/** Sheets that wrap round a solid without touching it, and cross each other: they enclose nothing, the solid does. */
template <geom::CoordType C> void test_round_a_solid()
{
  for (int64_t order = 0; order < 6; order++) {
    CrossingSheets<C> s(order);
    s.box(0, {0, 0, 0}, {8, 8, 8}, false);
    s.box(1, {-8, -8, -8}, {16, 16, 16}, true, 1); /* 6 to 10: a crate without a lid */
    s.box(2, {-4, -4, -4}, {12, 12, 24}, true, 0); /* 11 to 15: a hood without a floor, whose top is above the crate */
    s.box(3, {-12, -12, 2}, {20, 20, 4}, true, 5); /* 16 to 20: a slab without a side, through crate and hood */
    s.face(4, {{{-12, -12, 12}, {20, -12, 12}, {20, 20, 12}, {-12, 20, 12}}}); /* 21 */
    if (!s.build()) {
      return;
    }
    RegionReport rr;
    UT_CHECK(build_regions(s.k, rr) && s.k.regions.live_count() == 2);
    const ValidationReport rep = validate(s.k, ValidateLevel::Global);
    const NumberPairs left = s.pairs(rep);
    for (const auto &[a, b] : left) {
      UT_CHECK(a < 6 && b >= 16 && b <= 20); /* only the slab meets the solid */
    }
    UT_CHECK(left.size() == 8); /* its two large sides meet four walls each */
    UT_CHECK(s.pairs(validate(s.k, ValidateLevel::Global, CrossingRule::Never)).size() > left.size() + 10);
    for (int n = 6; n < s.faces; n++) {
      UT_CHECK(s.k.region(s[n], 0) == s.k.region(s[n], 1));
    }
    Editor<C> ed(s.k, &s.j);
    EXPECT_EDIT(ed, ed.compact(), EditCode::Ok);
    UT_CHECK(s.pairs(validate(s.k, ValidateLevel::Global)) == left);
  }
}

/** Which region is occupied is kept per region, and edits near marked sheets carry it on. */
template <geom::CoordType C> void test_occupancy()
{
  CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, false);
  s.face(1, {{{24, 0, 0}, {40, 0, 0}, {40, 16, 0}, {24, 16, 0}}});
  s.face(2, {{{28, 4, -8}, {36, 4, -8}, {36, 4, 8}, {28, 4, 8}}});
  s.build();
  Editor<C> ed(s.k, &s.j);
  const auto inside = [&] { return RegionRef(std::max(s.k.region(s[0], 0).i, s.k.region(s[0], 1).i)); };
  const std::pair<RegionRef, Occupancy> solid[1] = {{inside(), Occupancy::Solid}};
  EXPECT_EDIT(ed, set_occupancy<C>(ed, solid), EditCode::Ok);
  UT_CHECK(occupancy(s.k, inside()) == Occupancy::Solid);
  const Before<C> before(s.k, s.j);
  FaceRef other;
  EXPECT_EDIT(ed, ed.split_face(s[6], s.corner(1, {24, 0, 0}), s.corner(1, {40, 16, 0}), &other), EditCode::Ok);
  EXPECT_EDIT(ed, ed.flip_face(s[7]), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(occupancy(s.k, inside()) == Occupancy::Solid && s.marked(other) && s.valid());
  while (s.j.undo_count() > before.undo) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  UT_CHECK(content_hash(s.k) == before.content);
}

/** Sheets with a curved edge, and bent ones, which have a projection axis. Both keep flags in the same byte. */
template <geom::CoordType C> void test_curved_and_bent()
{
  if constexpr (!geom::ExactCoord<C>) {
    CrossingSheets<C> s;
    s.face(0, {{{0, 0, 0}, {256, 0, 0}, {256, 256, 0}, {0, 256, 0}}});
    s.face(1, {{{64, -32, -64}, {192, -32, -64}, {192, -32, 64}, {64, -32, 64}}}); /* beside it, until its edge bulges */
    s.build();
    s.k.set_allows_projectable(true);
    Editor<C> ed(s.k, &s.j);
    ed.options().validate = ValidateMode::Local;
    const Before<C> before(s.k, s.j);
    const FaceRef both[2] = {s[0], s[1]};
    const auto bulge = [&](double by) {
      const VertRef a = s.corner(0, {0, 0, 0}), b = s.corner(0, {256, 0, 0});
      const EdgeRef e = s.edge(a, b);
      const auto vs = s.k.edge_verts(e);
      litestl::attr::PoolRef ref;
      double length = 0;
      UT_CHECK(test::arc_carrier<C>(ed, vs[0], vs[1], vs[0] == a ? by : -by, &ref, &length) == EditCode::Ok);
      return ed.set_edge_curve(e, ref, 0, length);
    };
    EXPECT_EDIT(ed, bulge(1.0), EditCode::Ok);
    UT_CHECK(s.pairs(validate(s.k, ValidateLevel::Global, CrossingRule::Never)) == (NumberPairs{{0, 1}}));
    CHECK_REFUSED(s, ed, ed.set_may_cross(both, false), (NumberPairs{{0, 1}}), false);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_may_cross(both, false), EditCode::Ok);
    CHECK_REFUSED(s, ed, bulge(1.0), (NumberPairs{{0, 1}}), false);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    UT_CHECK(content_hash(s.k) == before.content);

    const VertRef v[1] = {s.corner(0, {0, 0, 0})};
    const geom::Point<C> low[1] = {at<C>({0, 0, -40})};
    const VertRef w[2] = {s.corner(1, {64, -32, -64}), s.corner(1, {192, -32, -64})};
    const geom::Point<C> under[2] = {at<C>({64, 32, -64}), at<C>({192, 32, -64})};
    EXPECT_EDIT(ed, ed.set_positions(v, low), EditCode::Ok);
    UT_CHECK(s.k.face_proj_axis(s[0]) >= 0 && s.marked(s[0]));
    EXPECT_EDIT(ed, ed.set_positions(w, under), EditCode::Ok);
    UT_CHECK(s.pairs(validate(s.k, ValidateLevel::Global, CrossingRule::Never)) == (NumberPairs{{0, 1}}) && s.valid());
    CHECK_REFUSED(s, ed, ed.set_may_cross(both, false), (NumberPairs{{0, 1}}), false);
    /* flat again, it loses the axis and keeps the mark */
    const geom::Point<C> flat[1] = {at<C>({0, 0, 0})};
    EXPECT_EDIT(ed, ed.set_positions(v, flat), EditCode::Ok);
    UT_CHECK(s.k.face_proj_axis(s[0]) < 0 && s.marked(s[0]));
  }
}

template <geom::CoordType C> void test_all()
{
  test_set<C>();
  test_in_transactions<C>();
  test_on_a_solid<C>();
  for (const ValidateMode mode : kModes) {
    for (int64_t order = 0; order < 4; order++) {
      test_closing<C>(mode, order);
      test_tube<C>(mode, order);
      test_band<C>(mode, order);
    }
  }
  test_unchecked<C>();
  test_kept<C>();
  test_join_differs<C>();
  test_drag<C>();
  test_round_a_solid<C>();
  test_occupancy<C>();
  test_curved_and_bent<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  test_all<double>();
  test_all<float>();
  test_all<geom::Lattice>();
  return ut_test_end();
}
