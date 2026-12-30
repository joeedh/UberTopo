/* Editor::set_side_regions: tells the next rebuild of the regions where a new face's sides were, so that a solid whose
 * faces are all new stays solid. */

#include <algorithm>
#include <vector>

#include "support/occupancy_fixture.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using geom::Lattice;
using test::face_verts;
using test::Fixture;
using test::GridBuilder;
using test::O;

namespace {

/* Removes all faces of a solid box and makes them again. */
template <geom::CoordType C> void test_all_new(bool tell)
{
  Fixture<C> f;
  UT_CHECK(f.box());
  set_occupancy(f.k, f.k.region(FaceRef(0), BACK), O::Solid);
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  const auto start = content_hash(f.k);
  struct Old {
    std::vector<VertRef> verts;
    ident::PersistentId id;
    U32x2 regions;
  };
  std::vector<Old> old;
  f.k.faces.for_each_live([&](uint32_t i) {
    old.push_back({face_verts(f.k, FaceRef(i)), f.k.face_id(FaceRef(i)), f.k.faces.template get<".f.region">()[i]});
  });
  EDIT_OK(ed, ed.begin("again"));
  for (const Old &o : old) {
    FaceRef face;
    f.k.faces.for_each_live([&](uint32_t i) { face = f.k.face_id(FaceRef(i)) == o.id ? FaceRef(i) : face; });
    EDIT_OK(ed, ed.kill_face(face));
  }
  std::vector<FaceRef> made;
  for (const Old &o : old) {
    const uint32_t n = uint32_t(o.verts.size());
    FaceRef face;
    EDIT_OK(ed, ed.make_face(o.verts, {&n, 1}, o.id, 0, {}, {}, &face));
    if (tell) {
      EDIT_OK(ed, ed.set_side_regions(face, o.regions));
      UT_CHECK((f.k.faces.template get<".f.region">()[face.i] == o.regions));
    }
    made.push_back(face);
  }
  EDIT_OK(ed, ed.commit());
  test::undo_redo_all(f, ed, start);
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(f.valid());
  UT_CHECK(occupancy(f.k, f.k.region(made[0], BACK)) == (tell ? O::Solid : O::Unknown));
  UT_CHECK(occupancy(f.k, f.k.region(made[0], FRONT)) == O::Empty);
  test::undo_redo_all(f, ed, start);
}

template <geom::CoordType C> void test_refusals()
{
  Fixture<C> f;
  UT_CHECK(f.box());
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  const uint32_t inside = f.k.region(FaceRef(0), BACK).i;
  const auto start = content_hash(f.k);
  EXPECT_EDIT(ed, ed.set_side_regions(FaceRef(0), {0, inside}), EditCode::BadArgument); /* not dirty */
  EXPECT_EDIT(ed, ed.set_side_regions(FaceRef(99), {0, inside}), EditCode::DeadElement);
  EXPECT_EDIT(ed, ed.set_side_regions(FaceRef(0), {0, 99}), EditCode::DeadElement);
  UT_CHECK(content_hash(f.k) == start && f.j.undo_count() == 0);

  /* without a statement about any region there is nothing to keep */
  EDIT_OK(ed, ed.kill_face(FaceRef(0)));
  const uint32_t steps = f.j.undo_count();
  const auto open = content_hash(f.k);
  EDIT_OK(ed, ed.set_side_regions(FaceRef(1), {0, inside}));
  UT_CHECK(f.j.undo_count() == steps && content_hash(f.k) == open);
}

/* It is a step of its own that undo takes back. */
template <geom::CoordType C> void test_step()
{
  Fixture<C> f;
  UT_CHECK(f.box());
  const RegionRef inside = f.k.region(FaceRef(0), BACK);
  set_occupancy(f.k, inside, O::Solid);
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  EDIT_OK(ed, ed.kill_face(FaceRef(0)));
  const auto regions = [&] { return f.k.faces.template get<".f.region">()[1]; };
  const U32x2 before = regions(), other = {inside.i, NONE};
  EDIT_OK(ed, ed.set_side_regions(FaceRef(1), other));
  UT_CHECK(regions() == other && f.j.undo_count() == 2);
  EDIT_OK(ed, ed.undo());
  UT_CHECK(regions() == before);
  EDIT_OK(ed, ed.redo());
  UT_CHECK(regions() == other);
}

} // namespace

int main()
{
  for (const bool tell : {true, false}) {
    test_all_new<double>(tell);
    test_all_new<float>(tell);
    test_all_new<Lattice>(tell);
  }
  test_refusals<double>();
  test_refusals<Lattice>();
  test_step<double>();
  test_step<Lattice>();
  return ut_test_end();
}
