#pragma once

/* Small meshes as lists of corners, for the tests of open edges and add_face (plan 2026-12-24-open-edges-add-face). Each
 * can be numbered anew, so that a walk over its rows starts elsewhere. No coredcc. */

#include <algorithm>
#include <array>
#include <memory>
#include <random>
#include <set>
#include <vector>

#include "ubertopo/topo/query/open_edges.h"

#include "ops_fixture.h"

namespace ops_test {

using V3 = std::array<double, 3>;
using Face = std::vector<uint32_t>;
/* a loop or face by its corners, without their order */
using Corners = std::set<uint32_t>;

struct Lists {
  std::vector<V3> points;
  std::vector<Face> faces;

  uint32_t add(const V3 &p)
  {
    const auto it = std::find(points.begin(), points.end(), p);
    if (it != points.end()) {
      return uint32_t(it - points.begin());
    }
    points.push_back(p);
    return uint32_t(points.size() - 1);
  }
  void quad(const V3 &a, const V3 &b, const V3 &c, const V3 &d)
  {
    faces.push_back({add(a), add(b), add(c), add(d)});
  }
  /* the six faces of the box, looking out: -x, +x, -y, +y, -z, +z */
  void box(const V3 &lo, const V3 &hi)
  {
    const auto p = [&](int x, int y, int z) { return V3{x ? hi[0] : lo[0], y ? hi[1] : lo[1], z ? hi[2] : lo[2]}; };
    quad(p(0, 0, 0), p(0, 0, 1), p(0, 1, 1), p(0, 1, 0));
    quad(p(1, 0, 0), p(1, 1, 0), p(1, 1, 1), p(1, 0, 1));
    quad(p(0, 0, 0), p(1, 0, 0), p(1, 0, 1), p(0, 0, 1));
    quad(p(0, 1, 0), p(0, 1, 1), p(1, 1, 1), p(1, 1, 0));
    quad(p(0, 0, 0), p(0, 1, 0), p(1, 1, 0), p(1, 0, 0));
    quad(p(0, 0, 1), p(1, 0, 1), p(1, 1, 1), p(0, 1, 1));
  }
  Lists without(const std::set<size_t> &gone) const
  {
    Lists out{points, {}};
    for (size_t f = 0; f < faces.size(); f++) {
      if (!gone.count(f)) {
        out.faces.push_back(faces[f]);
      }
    }
    return out;
  }
};

/* @p l as a complex, its vertices and faces in an order that @p seed gives (0: as listed), its faces starting anywhere,
 * and with @p flip some of them turned round. */
struct Shuffled : Made {
  topo::Editor<double> ed;

  Shuffled(const Lists &l, uint32_t seed, bool flip = false) : Made(arrays(l, seed, flip), "mesh"), ed(k, &j)
  {
    UT_CHECK(ok);
    index_.assign(k.verts.capacity(), 0);
    k.verts.for_each_live([&](uint32_t v) {
      const auto &p = k.pos(topo::VertRef(v));
      index_[v] = uint32_t(std::find(l.points.begin(), l.points.end(), V3{p[0], p[1], p[2]}) - l.points.begin());
    });
  }
  /* the number in the lists of a vertex row, NONE for one made since, and back */
  uint32_t number(uint32_t row) const
  {
    return row < index_.size() ? index_[row] : topo::NONE;
  }
  topo::VertRef vert(uint32_t number) const
  {
    uint32_t out = topo::NONE;
    k.verts.for_each_live([&](uint32_t v) { out = this->number(v) == number ? v : out; });
    return topo::VertRef(out);
  }
  std::vector<std::vector<uint32_t>> loops() const
  {
    const std::vector<uint32_t> open = topo::open_edges(k);
    return topo::open_loops(k, std::span<const uint32_t>(open.data(), open.size()));
  }
  /* the loops by their corners' numbers */
  std::multiset<Corners> loop_corners() const
  {
    std::multiset<Corners> out;
    for (const std::vector<uint32_t> &l : loops()) {
      Corners c;
      for (const uint32_t v : l) {
        c.insert(number(v));
      }
      UT_CHECK(c.size() == l.size());
      out.insert(std::move(c));
    }
    return out;
  }

private:
  std::vector<uint32_t> index_;

  static ops::MeshArrays arrays(const Lists &l, uint32_t seed, bool flip)
  {
    std::mt19937 rng(seed);
    std::vector<uint32_t> order(l.points.size()), to(l.points.size());
    for (uint32_t i = 0; i < order.size(); i++) {
      order[i] = i;
    }
    std::vector<Face> faces = l.faces;
    if (seed) {
      std::shuffle(order.begin(), order.end(), rng);
      std::shuffle(faces.begin(), faces.end(), rng);
    }
    ops::MeshArrays a;
    for (uint32_t i = 0; i < order.size(); i++) {
      to[order[i]] = i;
      for (const double x : l.points[order[i]]) {
        a.positions.append(x);
      }
    }
    for (Face &f : faces) {
      if (seed) {
        std::rotate(f.begin(), f.begin() + rng() % f.size(), f.end());
      }
      if (flip && rng() % 2) {
        std::reverse(f.begin(), f.end());
      }
      a.loop_sizes.append(uint32_t(f.size()));
      for (const uint32_t v : f) {
        a.loops.append(to[v]);
      }
    }
    return a;
  }
};

} // namespace ops_test
