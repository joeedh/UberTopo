#pragma once

/* Meshes made to break the check for crossing faces: small clusters of faces
 * over a few shared corners, so that many of them touch, cross or lie flat on
 * each other, with polygons, holes, curved edges and wires among them, and
 * coordinates of every size that the predicates take. */

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/validate.h"

#include "curve_fixture.h"
#include "splitmix64.h"
#include "topo_fixtures.h"

namespace ubertopo::test {

using litestl::test::SplitMix64;

/** How the whole numbers that a mesh is made of become coordinates. */
enum class Place { Whole, Tiny, Huge, Tenths, FarTenths, Turned, OneStepOff, Stretched, FarWhole, Largest, Count };

/** Lattice takes whole numbers only. */
template <geom::CoordType C> bool place_fits(Place p)
{
  return !geom::ExactCoord<C> || p == Place::Whole || p == Place::Stretched || p == Place::FarWhole || p == Place::Largest;
}

template <geom::CoordType C> struct Placer {
  using P = geom::Point<C>;
  Place place;
  double turn[3][3];

  Placer(Place p, SplitMix64 &rng) : place(p)
  {
    const double a = 10 * rng.unit(), b = 10 * rng.unit(), ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
    const double m[3][3] = {{ca * cb, -sa, ca * sb}, {sa * cb, ca, sa * sb}, {-sb, 0, cb}};
    std::copy(&m[0][0], &m[0][0] + 9, &turn[0][0]);
  }

  P operator()(const I3 &q, SplitMix64 &rng) const
  {
    if constexpr (geom::ExactCoord<C>) {
      if (place == Place::Largest) { /* the largest is 2^26 */
        return P(C((q[0] - kHalf) << 18), C(q[1] << 18), C(q[2] << 18));
      }
      const int64_t scale = place == Place::Whole ? 1 : place == Place::Stretched ? 1000 : 7;
      const int64_t far_away = place == Place::FarWhole ? 60000000 : 0;
      return P(C(q[0] * scale), C(q[1] * scale + far_away), C(q[2] * scale - far_away));
    }
    else {
      constexpr bool is_float = std::is_same_v<C, float>;
      double d[3] = {double(q[0]), double(q[1]), double(q[2])};
      switch (place) {
        case Place::Tiny:
          return scaled(d, std::ldexp(1.0, is_float ? -140 : -149), 0);
        case Place::Huge:
          return scaled(d, std::ldexp(1.0, is_float ? 110 : 185), 0);
        case Place::Tenths:
          return scaled(d, 0.1, 0);
        case Place::FarTenths:
          return scaled(d, 0.1, is_float ? 1e3 : 1e7);
        case Place::FarWhole:
          return scaled(d, 1, std::ldexp(1.0, is_float ? 20 : 49));
        case Place::Largest: { /* the largest are 2^200, and for float just below 2^128 */
          const double by = std::ldexp(1.0, is_float ? 120 : 192);
          return P(C((d[0] - kHalf) * by), C(d[1] * by), C(d[2] * by));
        }
        case Place::Stretched:
          return P(C(d[0] * 1e9), C(d[1]), C(d[2] * 1e-9));
        case Place::Turned: {
          P p;
          for (int i = 0; i < 3; i++) {
            p[i] = C(turn[i][0] * d[0] + turn[i][1] * d[1] + turn[i][2] * d[2]);
          }
          return p;
        }
        case Place::OneStepOff: {
          P p = scaled(d, 1, 1);
          for (int i = 0; i < 3; i++) {
            const uint64_t r = rng.below(6);
            p[i] = r == 0 ? std::nextafter(p[i], C(INFINITY)) : r == 1 ? std::nextafter(p[i], C(-INFINITY)) : p[i];
          }
          return p;
        }
        default:
          return scaled(d, 1, 0);
      }
    }
  }

private:
  static constexpr int64_t kHalf = 224; /* of the length of 12 clusters: from below -2^7 to above 2^7 */

  static P scaled(const double d[3], double by, double plus)
  {
    return P(C(d[0] * by + plus), C(d[1] * by + plus), C(d[2] * by + plus));
  }
};

/** What a run of random meshes contained, so that a test can ask for all of it. */
struct MessyCounts {
  int meshes = 0, faces = 0, polygons = 0, holes = 0, curves = 0, wires = 0;
};

template <geom::CoordType C> class MessyMesh {
public:
  topo::Complex<C> k;
  bool ok = false;

  MessyMesh(SplitMix64 &rng, Place place, int clusters, MessyCounts &counts) : rng_(rng), placer_(place, rng), counts_(counts)
  {
    const bool small = place != Place::Tiny && place != Place::Huge && place != Place::Stretched && place != Place::FarWhole &&
                       place != Place::FarTenths && place != Place::Largest; /* curves aren't made for sizes far from 1 */
    const uint64_t extra = rng.below(4);
    curves_ = extra == 0 && small;
    wires_ = extra == 1;
    for (int c = 0; c < clusters; c++) {
      cluster(c);
    }
    build();
  }

  /** Another place for a vertex: near those of its own cluster. */
  geom::Point<C> elsewhere(topo::VertRef v)
  {
    I3 q = grid_[key_of_id_.at(k.vert_id(v))];
    q[rng_.below(3)] += rng_.range(-1, 1);
    return placer_(q, rng_);
  }

private:
  using Loops = std::vector<std::vector<uint32_t>>;
  using Edge = std::pair<uint32_t, uint32_t>;

  SplitMix64 &rng_;
  Placer<C> placer_;
  MessyCounts &counts_;
  bool curves_, wires_;
  std::vector<I3> grid_;
  std::vector<geom::Point<C>> points_;
  std::vector<Loops> faces_;
  std::vector<Edge> wire_ends_;
  std::map<ident::PersistentId, uint32_t> key_of_id_;

  static ident::PersistentId id(uint32_t kind, uint32_t n)
  {
    return pid(n + 1, kind);
  }
  uint32_t corner(const I3 &q)
  {
    grid_.push_back(q);
    points_.push_back(placer_(q, rng_));
    return uint32_t(points_.size() - 1);
  }

  /** Whether the face is valid by itself. */
  bool good(const Loops &loops) const
  {
    topo::Complex<C> one;
    return complex_of({loops}, {}, one) && topo::validate(one, topo::ValidateLevel::Global).ok();
  }
  bool complex_of(const std::vector<Loops> &faces, const std::vector<Edge> &wires, topo::Complex<C> &out) const
  {
    topo::Builder<C> b;
    std::map<uint32_t, uint32_t> keys;
    const auto key = [&](uint32_t v) {
      const auto [it, fresh] = keys.try_emplace(v, 0);
      if (fresh) {
        it->second = b.vertex(id(1, v), points_[v]);
      }
      return it->second;
    };
    for (uint32_t f = 0; f < faces.size(); f++) {
      std::vector<uint32_t> ks, sizes;
      for (const auto &l : faces[f]) {
        sizes.push_back(uint32_t(l.size()));
        for (const uint32_t v : l) {
          ks.push_back(key(v));
        }
      }
      b.face(id(2, f), ks, sizes);
    }
    for (uint32_t w = 0; w < wires.size(); w++) {
      const uint32_t a = key(wires[w].first), c = key(wires[w].second);
      b.wire(id(3, w), a, c);
    }
    topo::BuildReport rep;
    topo::BuildPolicy policy;
    policy.allow_projectable_faces = true;
    return b.build(out, rep, policy);
  }

  void cluster(int c)
  {
    /* corners in a small cube, on a plane, or on a plane but for two of them */
    const uint64_t kind = rng_.below(6);
    const bool flat = kind >= 3, level = curves_ || rng_.coin();
    const int64_t side = flat ? rng_.range(3, 7) : rng_.range(2, 4), sx = rng_.range(-1, 1), sy = rng_.range(-1, 1);
    const int n = int(rng_.range(5, 10));
    const int64_t at = 40 * c;
    std::vector<uint32_t> corners;
    for (int i = 0; i < n; i++) {
      I3 q = {rng_.range(0, side - 1), rng_.range(0, side - 1), 0};
      q[2] = !flat ? rng_.range(0, side - 1) : level ? 0 : sx * q[0] + sy * q[1];
      if (kind == 5 && i >= n - 2) {
        q[2] += rng_.range(-1, 1);
      }
      q[0] += at;
      corners.push_back(corner(q));
    }
    std::set<Edge> edges;
    const int64_t want = rng_.range(2, 5);
    for (int64_t f = 0; f < want; f++) {
      for (int tries = 0; tries < 30; tries++) {
        std::vector<uint32_t> loop = corners;
        const size_t m = rng_.coin() ? 3 : std::min(size_t(n), size_t(3 + rng_.below(flat ? 5 : 3)));
        for (size_t i = 0; i < m; i++) {
          std::swap(loop[i], loop[i + size_t(rng_.below(loop.size() - i))]);
        }
        loop.resize(m);
        Loops loops = {loop};
        if (!good(loops)) {
          continue;
        }
        if (flat && level && kind != 5 && rng_.below(3) == 0) {
          loops = with_square_round(loop, at, side);
        }
        add_face(loops, edges);
        break;
      }
    }
    for (int w = 0; wires_ && w < 2; w++) {
      const uint32_t a = corners[size_t(rng_.below(uint64_t(n)))], b = corners[size_t(rng_.below(uint64_t(n)))];
      if (geom::lex_compare<C>(points_[a], points_[b]) != 0 && edges.insert(std::minmax(a, b)).second) {
        wire_ends_.push_back(std::minmax(a, b));
      }
    }
  }

  /** The polygon as the hole of a square, if that is a valid face. */
  Loops with_square_round(std::vector<uint32_t> loop, int64_t at, int64_t side)
  {
    std::vector<uint32_t> square;
    for (const auto &[x, y] : {std::pair<int64_t, int64_t>{-1, -1}, {side, -1}, {side, side}, {-1, side}}) {
      square.push_back(corner({at + x, y, 0}));
    }
    for (int way = 0; way < 2; way++) {
      if (good({square, loop})) {
        return {square, loop};
      }
      std::reverse(square.begin(), square.end());
    }
    return {loop};
  }

  void add_face(const Loops &loops, std::set<Edge> &edges)
  {
    counts_.polygons += loops[0].size() > 3;
    counts_.holes += loops.size() > 1;
    for (const auto &l : loops) {
      for (size_t i = 0; i < l.size(); i++) {
        edges.insert(std::minmax(l[i], l[(i + 1) % l.size()]));
      }
    }
    faces_.push_back(loops);
  }

  void build()
  {
    ok = complex_of(faces_, wire_ends_, k);
    if (!ok) {
      return;
    }
    for (uint32_t v = 0; v < points_.size(); v++) {
      key_of_id_[id(1, v)] = v;
    }
    counts_.meshes++;
    counts_.faces += int(faces_.size());
    counts_.wires += int(wire_ends_.size());
    if (curves_) {
      bend_edges();
    }
  }

  void bend_edges()
  {
    topo::Journal<C> j;
    topo::Editor<C> ed(k, &j);
    ed.options().validate = topo::ValidateMode::None;
    std::vector<uint32_t> edges;
    k.edges.for_each_live([&](uint32_t e) { edges.push_back(e); });
    for (const uint32_t e : edges) {
      if (rng_.below(3) != 0) {
        continue;
      }
      const auto vs = k.edge_verts(topo::EdgeRef(e));
      const double bend = (rng_.coin() ? 0.1 : -0.1) * double(rng_.range(1, 8));
      litestl::attr::PoolRef ref;
      double length = 0;
      if (arc_carrier<C>(ed, vs[0], vs[1], bend, &ref, &length) == topo::EditCode::Ok) {
        counts_.curves += ed.set_edge_curve(topo::EdgeRef(e), ref, 0, length) == topo::EditCode::Ok;
      }
    }
  }
};

} // namespace ubertopo::test
