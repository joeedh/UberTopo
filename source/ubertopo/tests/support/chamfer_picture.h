#pragma once

/* What a body looks like, by the ids of its faces, edges and vertices, for comparing before and after a chamfer. */

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "chamfer_bodies.h"
#include "ubertopo/ops/chamfer/chamfer.h"

namespace chamfer_test {

using ops::ChamferEdge;
using ops::ChamferRefusal;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

/* A face as places, for comparing before and after. */
struct FaceShape {
  std::vector<std::vector<D3>> loops;
  D3 normal{0, 0, 0}; /* its length is twice the area */
  D3 point{0, 0, 0};
  bool solid_in_front = false, solid_behind = false;
};
struct EdgeShape {
  PersistentId ends[2]; /* the smaller one first */
  D3 at[2];
  std::vector<PersistentId> faces;
};
/* What a complex holds, by id. */
struct Picture {
  std::map<PersistentId, FaceShape> faces;
  std::map<PersistentId, EdgeShape> edges;
  std::map<PersistentId, D3> verts;

  double volume() const
  {
    double six = 0;
    for (const auto &[id, f] : faces) {
      six += dot(f.normal, f.point);
    }
    return six / 6;
  }
};

template <geom::CoordType C> FaceShape shape_of(const topo::Complex<C> &k, FaceRef f)
{
  FaceShape s;
  k.for_each_loop(f, [&](topo::LoopRef l) {
    s.loops.emplace_back();
    k.for_each_coedge(l, [&](topo::CoedgeRef c) { s.loops.back().push_back(place<C>(k, k.start_vert(c))); });
  });
  const auto regions = k.faces.template get<".f.region">()[f.i];
  const auto solid = [&](uint32_t r) { return r != 0 && topo::occupancy(k, topo::RegionRef(r)) == topo::Occupancy::Solid; };
  s.solid_in_front = solid(regions[0]);
  s.solid_behind = solid(regions[1]);
  s.point = s.loops[0][0];
  for (const auto &loop : s.loops) {
    for (size_t i = 0; i < loop.size(); i++) {
      s.normal = plus(s.normal, cross(sub(loop[i], s.point), sub(loop[(i + 1) % loop.size()], s.point)));
    }
  }
  return s;
}

template <geom::CoordType C> Picture picture(const topo::Complex<C> &k)
{
  Picture p;
  k.faces.for_each_live([&](uint32_t f) { p.faces[k.face_id(FaceRef(f))] = shape_of<C>(k, FaceRef(f)); });
  k.verts.for_each_live([&](uint32_t v) { p.verts[k.vert_id(VertRef(v))] = place<C>(k, VertRef(v)); });
  k.edges.for_each_live([&](uint32_t e) {
    EdgeShape s;
    const auto vs = k.edge_verts(EdgeRef(e));
    const bool swap = k.vert_id(vs[1]) < k.vert_id(vs[0]);
    for (size_t i = 0; i < 2; i++) {
      s.ends[i] = k.vert_id(vs[swap ? 1 - i : i]);
      s.at[i] = place<C>(k, vs[swap ? 1 - i : i]);
    }
    k.for_each_radial(EdgeRef(e), [&](topo::CoedgeRef c) { s.faces.push_back(k.face_id(k.face_of(c))); });
    p.edges[k.edge_id(EdgeRef(e))] = s;
  });
  return p;
}

/* A group of faces around a vertex that are connected by edges there. An edge without faces is a fan of its own. */
struct Fan {
  std::set<PersistentId> faces, edges;
};

/* The fans at every vertex, those with the smaller faces first. Found by ids alone: two edges at a vertex belong to one fan
 * if a face has both, since a face goes through a vertex only once. */
class Fans {
public:
  explicit Fans(const Picture &p)
  {
    std::map<PersistentId, std::vector<PersistentId>> edges_at;
    for (const auto &[id, e] : p.edges) {
      edges_at[e.ends[0]].push_back(id);
      edges_at[e.ends[1]].push_back(id);
    }
    for (const auto &[v, edges] : edges_at) {
      std::vector<Fan> &fans = at_[v];
      for (const PersistentId &id : edges) {
        const std::vector<PersistentId> &faces = p.edges.at(id).faces;
        Fan joined{{faces.begin(), faces.end()}, {id}};
        for (size_t i = fans.size(); i-- > 0;) {
          if (std::any_of(faces.begin(), faces.end(), [&](const PersistentId &f) { return fans[i].faces.count(f) > 0; })) {
            joined.faces.insert(fans[i].faces.begin(), fans[i].faces.end());
            joined.edges.insert(fans[i].edges.begin(), fans[i].edges.end());
            fans.erase(fans.begin() + long(i));
          }
        }
        fans.push_back(std::move(joined));
      }
      std::sort(fans.begin(), fans.end(), [](const Fan &a, const Fan &b) { return a.faces < b.faces; });
    }
  }

  const std::vector<Fan> &at(PersistentId vertex) const
  {
    static const std::vector<Fan> none;
    const auto it = at_.find(vertex);
    return it == at_.end() ? none : it->second;
  }
  /* The fan at the vertex that has the edge. Empty if there is none. */
  const Fan &with(PersistentId vertex, PersistentId edge) const
  {
    static const Fan none;
    for (const Fan &f : at(vertex)) {
      if (f.edges.count(edge)) {
        return f;
      }
    }
    return none;
  }
  /* The fan that an entry of the result is about: the fans with a chamfered edge have one each, in order. */
  const Fan &of(const ops::ChamferResult &r, const ops::ChamferResult::Corner &c) const
  {
    static const Fan none;
    size_t before = 0;
    for (const auto &x : r.corners) {
      if (&x == &c) {
        break;
      }
      before += x.vertex == c.vertex;
    }
    for (const Fan &f : at(c.vertex)) {
      const bool chamfered =
          std::any_of(r.chamfers.begin(), r.chamfers.end(), [&](const auto &x) { return f.edges.count(x.edge) > 0; });
      if (chamfered && before-- == 0) {
        return f;
      }
    }
    return none;
  }

private:
  std::map<PersistentId, std::vector<Fan>> at_;
};

/* How far points can be from where they should be, in units: rounding, and what the solver's own numbers are off. */
template <geom::CoordType C> constexpr double slack()
{
  return std::is_same_v<C, geom::Lattice> ? 1.01 / kLatticeUnit : std::is_same_v<C, float> ? 3e-6 : 1e-9;
}

/* A narrow face's normal is as far off as its points are, over its width. */
inline bool faces_to(const FaceShape &f, const D3 &n, double off)
{
  double around = 0;
  for (const auto &loop : f.loops) {
    for (size_t i = 0; i < loop.size(); i++) {
      around += len(sub(loop[(i + 1) % loop.size()], loop[i]));
    }
  }
  const double along = dot(n, f.normal);
  return along > 0 && len(plus(f.normal, n, -along)) <= 1e-6 * along + 4 * off * around;
}

} // namespace chamfer_test
