#pragma once

/* For the tests of what ops::chamfer does with columns: values on corners and faces, told apart by ids. */

#include "litestl/attr/column.h"
#include "chamfer_run.h"

namespace chamfer_test {

using litestl::attr::Column;
using litestl::math::double2;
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

/* A chamfer's plane, from the edge as it was and the two distances. */
struct Cut {
  D3 from, dir;
  double length = 0;
  PersistentId face[2]; /* side A and side B */
  D3 foot[2];           /* from the edge to the contact line on each side */

  /* before corners cut it */
  double area() const
  {
    return length * len(sub(foot[0], foot[1]));
  }
  /* Where a point of the chamfer lies in the plane of the face of @p side, after the chamfer is unfolded about the contact
   * line there. */
  D3 unfolded(size_t side, const D3 &p) const
  {
    const D3 line = plus(from, foot[side]), d = sub(p, line);
    return plus(plus(line, dir, dot(d, dir)), unit(foot[side]), -dot(d, unit(sub(foot[1 - side], foot[side]))));
  }
};
template <geom::CoordType C>
Cut cut_of(const Picture &before, PersistentId edge, PersistentId side_a, const ChamferEdge &input)
{
  const EdgeShape &e = before.edges.at(edge);
  Cut out;
  out.from = e.at[0];
  out.dir = unit(sub(e.at[1], e.at[0]));
  out.length = len(sub(e.at[1], e.at[0]));
  UT_CHECK(e.faces.size() == 2 && (e.faces[0] == side_a || e.faces[1] == side_a));
  for (const PersistentId &face : e.faces) {
    const size_t side = face == side_a ? 0 : 1;
    const FaceShape &shape = before.faces.at(face);
    out.face[side] = face;
    for (const auto &loop : shape.loops) {
      for (size_t j = 0; j < loop.size(); j++) {
        const D3 &a = loop[j], &b = loop[(j + 1) % loop.size()];
        if ((a == e.at[0] && b == e.at[1]) || (a == e.at[1] && b == e.at[0])) {
          out.foot[side] = plus({0, 0, 0}, unit(cross(shape.normal, sub(b, a))), input.distance[side] / unit_of<C>());
        }
      }
    }
  }
  return out;
}

/* The vote of chamfers about what an end face or a patch gets, by the rules in chamfer.h. */
template <typename T> struct Voter {
  PersistentId edge;
  double area = 0;
  T value;
  PersistentId follows;
  size_t chamfer = 0;
};
template <typename T> struct Vote {
  T value;
  PersistentId follows; /* the face of the largest chamfer with that value, and that chamfer */
  size_t chamfer = 0;
  /* how it was decided, for counting: with other values as frequent, with as much area too, against more area */
  bool one = false, tie = false, equal = false, smaller = false;
};
template <typename T> Vote<T> count_votes(std::vector<Voter<T>> list)
{
  const auto larger = [](double a, double b) { return a > b * (1 + 1e-9); };
  std::sort(list.begin(), list.end(), [](const Voter<T> &a, const Voter<T> &b) { return a.edge < b.edge; });
  struct Group {
    int count = 0;
    double area = 0;
    const Voter<T> *first = nullptr, *largest = nullptr;
  };
  std::map<T, Group> groups;
  for (const Voter<T> &v : list) {
    Group &g = groups[v.value];
    g.count++;
    g.area += v.area;
    g.first = g.first ? g.first : &v;
    g.largest = !g.largest || larger(v.area, g.largest->area) ? &v : g.largest;
  }
  const auto better = [&](const Group &g, const Group &h) {
    return g.count != h.count        ? g.count > h.count :
           larger(g.area, h.area)    ? true :
           larger(h.area, g.area)    ? false :
                                       g.first->edge < h.first->edge;
  };
  const Group *best = nullptr;
  for (const auto &[value, g] : groups) {
    best = !best || better(g, *best) ? &g : best;
  }
  Vote<T> out{best->first->value, best->largest->follows, best->largest->chamfer, groups.size() == 1};
  for (const auto &[value, g] : groups) {
    const bool same = &g != best && g.count == best->count;
    out.tie = out.tie || same;
    out.equal = out.equal || (same && !larger(best->area, g.area));
    out.smaller = out.smaller || (g.count < best->count && larger(g.area, best->area));
  }
  return out;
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
