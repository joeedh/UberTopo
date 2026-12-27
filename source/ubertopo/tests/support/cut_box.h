#pragma once

/* A box cut into many small faces by the editor, or built with them, for the
 * test and the benchmark of the editor's grid of cells. */

#include <algorithm>
#include <map>
#include <span>
#include <tuple>
#include <vector>

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/regions.h"

namespace ubertopo::test {

/** Adds the box [lo, lo + size] whose sides are divided into @p nx parts along
 * x and @p nz along z: 2 nx nz + 2 nx + 2 nz faces. */
inline void add_box(topo::Builder<double> &b, uint32_t id, const geom::Point<double> &lo, const geom::Point<double> &size,
                    int nx, int nz)
{
  using Key = std::tuple<int, int, int>;
  const ident::PersistentId root = ident::derive(ident::tag::TestOnly, id);
  std::map<Key, uint32_t> verts;
  const auto vert = [&](const Key &c) {
    const auto [x, y, z] = c;
    const auto it = verts.find(c);
    if (it != verts.end()) {
      return it->second;
    }
    const uint32_t v = b.vertex(ident::derive_generator(root, "v", x, y, z),
                                {lo[0] + size[0] * x / nx, lo[1] + size[1] * y, lo[2] + size[2] * z / nz});
    verts[c] = v;
    return v;
  };
  int faces = 0;
  /* the front is outside */
  const auto quad = [&](const Key &p, const Key &q, const Key &r, const Key &s) {
    b.face(ident::derive_generator(root, "f", faces++, 0, 0), {{vert(p), vert(q), vert(r), vert(s)}});
  };
  for (int x = 0; x < nx; x++) {
    for (int z = 0; z < nz; z++) {
      quad({x, 0, z}, {x + 1, 0, z}, {x + 1, 0, z + 1}, {x, 0, z + 1});
      quad({x, 1, z}, {x, 1, z + 1}, {x + 1, 1, z + 1}, {x + 1, 1, z});
    }
    quad({x, 0, 0}, {x, 1, 0}, {x + 1, 1, 0}, {x + 1, 0, 0});
    quad({x, 0, nz}, {x + 1, 0, nz}, {x + 1, 1, nz}, {x, 1, nz});
  }
  for (int z = 0; z < nz; z++) {
    quad({0, 0, z}, {0, 0, z + 1}, {0, 1, z + 1}, {0, 1, z});
    quad({nx, 0, z}, {nx, 1, z}, {nx, 1, z + 1}, {nx, 0, z + 1});
  }
}

/** One such box at the origin, with its regions. */
inline bool build_box(topo::Complex<double> &k, const geom::Point<double> &size, int nx, int nz)
{
  topo::Builder<double> b;
  add_box(b, 1, {0, 0, 0}, size, nx, nz);
  topo::BuildReport br;
  topo::RegionReport rr;
  return b.build(k, br) && topo::build_regions(k, rr);
}

/** The places of the cuts that divide [0, size] into @p n equal parts. */
inline std::vector<double> even_cuts(double size, int n)
{
  std::vector<double> at;
  for (int i = 1; i < n; i++) {
    at.push_back(size * i / n);
  }
  return at;
}

/** Cuts every face along the planes at the ascending coordinates @p at of
 * @p axis, with split_edge and split_face in one transaction. For faces that
 * are convex and edges that are parallel to an axis, such as a box's. */
inline topo::EditCode cut(topo::Editor<double> &ed, int axis, const std::vector<double> &at)
{
  using namespace topo;
  const Complex<double> &k = ed.complex();
  EditCode c = ed.begin("cut");
  const auto ends = [&](EdgeRef e) {
    const auto vs = k.edge_verts(e);
    const double p = k.pos(vs[0])[axis], q = k.pos(vs[1])[axis];
    return std::pair<double, double>(std::min(p, q), std::max(p, q));
  };
  std::vector<uint32_t> rows;
  k.edges.for_each_live([&](uint32_t e) { rows.push_back(e); });
  for (const uint32_t row : rows) {
    EdgeRef e(row);
    const auto [lo, hi] = ends(e);
    for (auto x = std::upper_bound(at.begin(), at.end(), lo); c == EditCode::Ok && x != at.end() && *x < hi; ++x) {
      auto p = k.pos(k.edge_verts(e)[0]);
      p[axis] = *x;
      EdgeRef other;
      c = ed.split_edge(e, p, nullptr, &other);
      if (c == EditCode::Ok && ends(other).second == hi) {
        e = other; /* the part that is still to be cut */
      }
    }
  }
  rows.clear();
  k.faces.for_each_live([&](uint32_t f) { rows.push_back(f); });
  while (c == EditCode::Ok && !rows.empty()) {
    const FaceRef f(rows.back());
    rows.pop_back();
    std::vector<std::pair<double, VertRef>> vs;
    k.for_each_coedge(k.first_loop(f), [&](CoedgeRef x) {
      const VertRef v = k.start_vert(x);
      vs.push_back({k.pos(v)[axis], v});
    });
    /* ties broken by the vertex, so that every standard library splits the same corners */
    std::sort(vs.begin(), vs.end(), [](const auto &a, const auto &b) {
      return a.first < b.first || (a.first == b.first && a.second.i < b.second.i);
    });
    std::vector<std::pair<double, VertRef>> inside;
    for (const auto &v : vs) {
      if (v.first > vs.front().first && v.first < vs.back().first) {
        inside.push_back(v);
      }
    }
    if (inside.size() < 2) {
      continue;
    }
    const size_t m = inside.size() / 4 * 2; /* two corners at each place: the middle one */
    FaceRef other;
    c = ed.split_face(f, inside[m].second, inside[m + 1].second, &other);
    if (c == EditCode::Ok) {
      rows.push_back(f.i);
      rows.push_back(other.i);
    }
  }
  if (c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  return ed.commit();
}

} // namespace ubertopo::test
