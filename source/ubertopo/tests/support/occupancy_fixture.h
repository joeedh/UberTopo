#pragma once

/* Shared by the tests of occupancy through edits (test_occupancy_edit.cc,
 * test_occupancy_random.cc). */

#include <vector>

#include "edit_fixture.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::test {

using O = topo::Occupancy;

inline EditorOptions occupancy_options(ValidateMode m = ValidateMode::None)
{
  EditorOptions o;
  o.validate = m;
  o.verify_redo = true;
  return o;
}

inline ident::PersistentId fresh_id()
{
  static uint64_t n = 1;
  return ident::derive(ident::tag::TestOnly, n++);
}

#define EDIT_OK(ed, call) EXPECT_EDIT(ed, call, EditCode::Ok)

template <geom::CoordType C> void build_grid(Fixture<C> &f, GridBuilder<C> &g)
{
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(f.k, br) && build_regions(f.k, rr));
}

template <geom::CoordType C> std::vector<VertRef> face_verts(const Complex<C> &k, FaceRef f)
{
  std::vector<VertRef> v;
  k.for_each_loop(f, [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { v.push_back(k.start_vert(c)); }); });
  return v;
}

template <geom::CoordType C> EditCode make_quad(Editor<C> &ed, const std::vector<VertRef> &v, FaceRef *out = nullptr)
{
  const uint32_t n = uint32_t(v.size());
  return ed.make_face(v, {&n, 1}, fresh_id(), 0, {}, {}, out);
}

/* undoes and redoes everything; the hashes return */
template <geom::CoordType C> void undo_redo_all(Fixture<C> &f, Editor<C> &ed, ident::PersistentId start)
{
  const ident::PersistentId end = content_hash(f.k);
  const uint32_t n = f.j.undo_count();
  while (ed.undo() == EditCode::Ok) {
  }
  UT_CHECK(content_hash(f.k) == start);
  uint32_t m = 0;
  while (ed.redo() == EditCode::Ok) {
    m++;
  }
  UT_CHECK(n == m && content_hash(f.k) == end);
}

} // namespace ubertopo::test
