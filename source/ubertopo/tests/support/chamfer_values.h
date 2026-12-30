#pragma once

/* For the tests of what ops::chamfer does with columns: values on corners and faces, told apart by ids. */

#include "litestl/attr/column.h"
#include "chamfer_run.h"

namespace chamfer_test {

using litestl::attr::Column;
using topo::CoedgeRef;
using topo::Grp;

/* Faces of these bodies may be off their planes by rounding, as chamfers can be with float and Lattice. */
inline BuildHow rounded(Map map = {})
{
  BuildHow how;
  how.projectable = true;
  how.map = std::move(map);
  return how;
}

using Key = std::pair<PersistentId, PersistentId>; /* a corner: its face and its vertex */

template <geom::CoordType C, typename Fn> void each_corner(const topo::Complex<C> &k, const Fn &fn)
{
  k.faces.for_each_live([&](uint32_t f) {
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) { fn(k.face_id(FaceRef(f)), k.vert_id(k.start_vert(c)), c); });
    });
  });
}

template <typename T, geom::CoordType C> Column<T> &column(topo::Complex<C> &k, Grp g, const char *name, T init = T{})
{
  return *topo::group_of(k, g).template ensure<Column<T>>(name, init);
}
template <typename T, geom::CoordType C> const Column<T> &column_of(const topo::Complex<C> &k, Grp g, const char *name)
{
  return static_cast<const Column<T> &>(*topo::group_of(k, g).find_any(name));
}

template <typename T, geom::CoordType C> std::map<Key, T> corner_values(const topo::Complex<C> &k, const char *name)
{
  std::map<Key, T> out;
  const auto &col = column_of<T>(k, Grp::Coedges, name);
  each_corner(k, [&](PersistentId f, PersistentId v, CoedgeRef c) { out[{f, v}] = col[c.i]; });
  return out;
}
template <typename T, geom::CoordType C> std::map<PersistentId, T> face_values(const topo::Complex<C> &k, const char *name)
{
  std::map<PersistentId, T> out;
  k.faces.for_each_live([&](uint32_t f) { out[k.face_id(FaceRef(f))] = column_of<T>(k, Grp::Faces, name)[f]; });
  return out;
}

template <geom::CoordType C> ops::ChamferResult run_input(Body<C> &b, const ops::ChamferInput &in)
{
  ops::ChamferResult r;
  const EditCode c = ops::chamfer<C>(*b.ed, in, r);
  UT_CHECK((c == EditCode::Ok) == (r.refusal == ChamferRefusal::None) && c == r.issue.code);
  return r;
}

inline Shape roof()
{
  /* as in test_ops_chamfer: the chamfer along the left half has to stop with an end face */
  Shape s;
  s.verts = {{0, 0, 0}, {8, 0, 0}, {8, 6, 0}, {0, 6, 0}, {0, 0, 4}, {4, 0, 4},
             {8, 0, 4}, {0, 6, 4}, {4, 6, 4}, {4, 6, 1}, {8, 6, 1}};
  s.faces = {{{0, 1, 6, 5, 4}}, {{3, 2, 1, 0}}, {{4, 5, 8, 7}}, {{5, 6, 10, 9}}, {{5, 9, 8}},
             {{0, 4, 7, 3}}, {{1, 2, 10, 6}}, {{2, 3, 7, 8, 9, 10}}};
  return s;
}

} // namespace chamfer_test
