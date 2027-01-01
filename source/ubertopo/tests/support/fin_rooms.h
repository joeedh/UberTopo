#pragma once

/* Rooms with fins and loose sheets in them, whose regions are known from how
 * they are made (test_region_fins).
 *
 * A fin is a face that hangs on an edge of a solid or of another fin, with the
 * same region on both sides. The sheets lie on the fins, run through them,
 * touch them with a corner or share one, but never meet a wall. Every side of
 * every face has a label, the space it lies in, so the regions are right
 * exactly if labels and regions correspond one to one.
 *
 * The places, in whole numbers:
 *  - a hall [0, 80] x [0, 48] x [0, 40] with two rooms in it that share a wall:
 *    A, with a solid block in it, and B, which a slanted partition with a
 *    window divides if a pane closes the window;
 *  - a hut [100, 124] x [0, 24]^2, which a partition always divides. */

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/side_winding.h"

#include "splitmix64.h"
#include "topo_fixtures.h"

namespace ubertopo::test {

using litestl::test::SplitMix64;

/** The labels of the spaces. The solids that random_solids() adds count on from Solids. */
enum Space : int { Outside, Hall, RoomA, RoomB, Block, HutEast, HutWest, BelowPane, Crate, Solids };

enum class FinKind : uint8_t { Wall, Fin, Partition, Pane, HutPartition, Sheet };

/** A corner. Corners at one place are the same vertex if their numbers are equal: 0 for walls and fins. */
struct FinCorner {
  I3 at;
  uint32_t own = 0;
  auto operator<=>(const FinCorner &) const = default;
};

struct FinFace {
  std::vector<std::vector<FinCorner>> loops;
  int label[2]; /* front, back */
  FinKind kind;
  uint32_t sheet = 0; /* the sheet that it belongs to */
};

inline I3 minus(const I3 &a, const I3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
inline I3 cross(const I3 &a, const I3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline int64_t dot(const I3 &a, const I3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/** Whole numbers as coordinates: as they are (exact in every type), or turned and moved, so that everything rounds. */
struct FinPlace {
  bool turned = false;
  double m[3][3] = {};

  static FinPlace turn(SplitMix64 &r)
  {
    FinPlace p;
    p.turned = true;
    const double a = 6 * r.unit(), b = 6 * r.unit(), ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
    const double m[3][3] = {{ca * cb, -sa, ca * sb}, {sa * cb, ca, sa * sb}, {-sb, 0, cb}};
    std::copy(&m[0][0], &m[0][0] + 9, &p.m[0][0]);
    return p;
  }
  template <geom::CoordType C> geom::Point<C> at(const I3 &q) const
  {
    if constexpr (!std::is_same_v<C, geom::Lattice>) {
      if (turned) {
        geom::Point<C> p;
        for (int i = 0; i < 3; i++) {
          p[i] = C(m[i][0] * double(q[0]) + m[i][1] * double(q[1]) + m[i][2] * double(q[2]) + 0.1);
        }
        return p;
      }
    }
    return pt<C>(q);
  }
};

class FinRooms {
public:
  std::vector<FinFace> faces;
  std::vector<uint8_t> live; /* by face: build() leaves out the others */
  uint32_t sheets = 0;

  /** @p pane: the window in room B's partition is closed. @p solids: a crate stands in the hall, with a fin through it,
   * and random_solids() has its place in room A, so no sheet goes there. */
  FinRooms(bool pane, bool solids) : solids_(solids)
  {
    hall();
    room_b(pane);
    hut();
    fins();
    const int above = RoomB, below = pane ? BelowPane : RoomB;
    if (solids) {
      box({70, 6, 10}, {78, 14, 16}, Hall, Crate);
      zones_.push_back({{70, 6, 10}, {78, 14, 16}, {}, 0, Crate, Crate});
      zones_.push_back({{56, 0, 0}, {80, 48, 10}, {}, 0, Hall, Hall});
      zones_.push_back({{56, 0, 16}, {80, 48, 40}, {}, 0, Hall, Hall});
    }
    else {
      zones_.push_back({{56, 0, 0}, {80, 48, 40}, {}, 0, Hall, Hall});
      zones_.push_back({{8, 8, 18}, {32, 40, 32}, {}, 0, RoomA, RoomA});
      zones_.push_back({{8, 8, 8}, {32, 28, 32}, {}, 0, RoomA, RoomA});
    }
    zones_.push_back({{12, 28, 12}, {18, 36, 18}, {}, 0, Block, Block});
    zones_.push_back({{32, 8, 8}, {56, 40, 32}, pane ? I3{0, -3, 4} : I3{}, 8, above, below});
    zones_.push_back({{100, 0, 0}, {124, 24, 24}, {1, -1, 0}, 100, HutEast, HutWest});
    zones_.push_back({{96, -12, 24}, {130, 30, 44}, {}, 0, Outside, Outside});
    collect_fin_points();
    live.assign(faces.size(), 1);
  }

  /** Adds up to @p n sheets of one or two faces. */
  void random_sheets(SplitMix64 &r, int n)
  {
    for (int tries = 0; n > 0 && tries < 200 * 20; tries++) {
      n -= random_sheet(r);
    }
    live.assign(faces.size(), 1);
  }

  /** Adds tetrahedra to room A, each with a corner on a fin; a fin can run through one. */
  void random_solids(SplitMix64 &r, int n)
  {
    const Zone room = {{8, 8, 8}, {32, 40, 32}, {}, 0, RoomA, RoomA};
    std::vector<std::pair<I3, I3>> boxes = {{{12, 28, 12}, {18, 36, 18}}}; /* the block */
    int label = Solids;
    for (int tries = 0; n > 0 && tries < 4000; tries++) {
      I3 p[4] = {fin_points_[size_t(r.below(fin_points_.size()))].at};
      for (int i = 1; i < 4; i++) {
        for (int a = 0; a < 3; a++) {
          p[i][a] = p[0][a] + r.range(-4, 4);
        }
      }
      I3 lo = p[0], hi = p[0];
      bool good = true;
      for (const I3 &q : p) {
        good = good && room.side(q) != 0;
        for (int a = 0; a < 3; a++) {
          lo[a] = std::min(lo[a], q[a]);
          hi[a] = std::max(hi[a], q[a]);
        }
      }
      for (const auto &[l, h] : boxes) {
        bool apart = false;
        for (int a = 0; a < 3; a++) {
          apart = apart || lo[a] > h[a] || hi[a] < l[a];
        }
        good = good && apart;
      }
      const int64_t volume = dot(cross(minus(p[1], p[0]), minus(p[2], p[0])), minus(p[3], p[0]));
      if (!good || volume == 0) {
        continue;
      }
      if (volume < 0) {
        std::swap(p[1], p[2]);
      }
      boxes.push_back({lo, hi});
      for (const auto &t : {std::array{0, 2, 1}, std::array{0, 1, 3}, std::array{1, 2, 3}, std::array{0, 3, 2}}) {
        add({{p[t[0]], p[t[1]], p[t[2]]}}, RoomA, label, FinKind::Wall);
      }
      label++;
      n--;
    }
    live.assign(faces.size(), 1);
  }

  /** Turns some faces round, with their labels. */
  void random_fronts(SplitMix64 &r)
  {
    for (FinFace &f : faces) {
      if (r.coin()) {
        for (auto &l : f.loops) {
          std::reverse(l.begin(), l.end());
        }
        std::swap(f.label[0], f.label[1]);
      }
    }
  }

  /** The space at a side, as the live faces divide it. */
  int label(size_t face, int side) const
  {
    const int l = faces[face].label[side];
    if (l == BelowPane && !(has(FinKind::Pane) && has(FinKind::Partition))) {
      return RoomB;
    }
    return l == HutWest && !has(FinKind::HutPartition) ? int(HutEast) : l;
  }

  static ident::PersistentId root(uint64_t seed)
  {
    return ident::derive_generator(ident::derive(ident::tag::TestOnly, std::string_view("fin-rooms")), "seed", int64_t(seed));
  }
  static ident::PersistentId face_id(uint64_t seed, size_t face)
  {
    return ident::derive_generator(root(seed), "f", int64_t(face));
  }

  /** The live faces. The @p seed determines the IDs (and so the order of vertices, faces and shells)
   * as well as the first corner of each loop. */
  template <geom::CoordType C> bool build(topo::Complex<C> &k, uint64_t seed, const FinPlace &place) const
  {
    topo::Builder<C> b;
    SplitMix64 r(seed);
    std::map<FinCorner, uint32_t> keys;
    std::map<FinCorner, int64_t> number; /* the same for every set of live faces */
    for (const FinFace &f : faces) {
      for (const auto &l : f.loops) {
        for (const FinCorner &c : l) {
          number.try_emplace(c, int64_t(number.size()));
        }
      }
    }
    for (size_t f = 0; f < faces.size(); f++) {
      std::vector<uint32_t> ks, sizes;
      for (const auto &l : faces[f].loops) {
        const size_t head = size_t(r.below(l.size()));
        sizes.push_back(uint32_t(l.size()));
        for (size_t i = 0; live[f] && i < l.size(); i++) {
          const FinCorner &c = l[(head + i) % l.size()];
          const auto [it, fresh] = keys.try_emplace(c, 0);
          if (fresh) {
            it->second = b.vertex(ident::derive_generator(root(seed), "v", number[c]), place.at<C>(c.at));
          }
          ks.push_back(it->second);
        }
      }
      if (live[f]) {
        b.face(face_id(seed, f), ks, sizes);
      }
    }
    topo::BuildReport rep;
    topo::BuildPolicy policy;
    policy.allow_projectable_faces = place.turned;
    return b.build(k, rep, policy);
  }

  /** The row of each face, NONE for one that isn't in @p k. */
  template <geom::CoordType C> std::vector<uint32_t> rows(const topo::Complex<C> &k, uint64_t seed) const
  {
    std::map<ident::PersistentId, uint32_t> by_id;
    k.faces.for_each_live([&](uint32_t f) { by_id[k.face_id(topo::FaceRef(f))] = f; });
    std::vector<uint32_t> out(faces.size(), topo::NONE);
    for (size_t f = 0; f < faces.size(); f++) {
      const auto it = by_id.find(face_id(seed, f));
      out[f] = it == by_id.end() ? topo::NONE : it->second;
    }
    return out;
  }

  /** Whether labels and regions correspond one to one, with nothing left over. */
  template <geom::CoordType C> bool regions_right(const topo::Complex<C> &k, const std::vector<uint32_t> &row) const
  {
    std::map<uint32_t, int> label_of;
    std::map<int, uint32_t> region_of;
    bool ok = !k.regions_dirty;
    for (size_t f = 0; ok && f < faces.size(); f++) {
      ok = (row[f] != topo::NONE) == bool(live[f]);
      for (int s = 0; ok && live[f] && s < 2; s++) {
        const uint32_t reg = k.region(topo::FaceRef(row[f]), uint32_t(s)).i;
        const int l = label(f, s);
        ok = label_of.try_emplace(reg, l).first->second == l && region_of.try_emplace(l, reg).first->second == reg &&
             (reg == 0) == (l == Outside);
      }
    }
    return ok && k.regions.live_count() == region_of.size();
  }

private:
  /** Where sheets go: strictly inside a box, and on one side of a plane if there is one. */
  struct Zone {
    I3 lo, hi, normal;
    int64_t from;
    int front, back; /* the labels of the plane's two sides */

    /** 1 or -1, or 0 if @p p isn't inside. */
    int side(const I3 &p) const
    {
      for (int i = 0; i < 3; i++) {
        if (p[i] <= lo[i] || p[i] >= hi[i]) {
          return 0;
        }
      }
      const int64_t d = dot(normal, p) - from;
      return normal == I3{} ? 1 : d > 0 ? 1 : d < 0 ? -1 : 0;
    }
  };
  struct FinPoint {
    I3 at;
    size_t fin; /* its face */
    bool corner;
  };

  bool solids_;
  std::vector<Zone> zones_;
  std::vector<FinPoint> fin_points_;

  bool has(FinKind kind) const
  {
    for (size_t f = 0; f < faces.size(); f++) {
      if (faces[f].kind == kind && live[f]) {
        return true;
      }
    }
    return false;
  }

  void add(const std::vector<std::vector<I3>> &loops, int front, int back, FinKind kind)
  {
    FinFace f = {{}, {front, back}, kind};
    for (const auto &l : loops) {
      f.loops.emplace_back();
      for (const I3 &p : l) {
        f.loops.back().push_back({p, 0});
      }
    }
    faces.push_back(f);
  }
  void fin(const std::vector<I3> &loop, int label)
  {
    add({loop}, label, label, FinKind::Fin);
  }

  /** The walls of a box, but for those that @p leave_out names: bits -z, +z, -y, +y, -x, +x. */
  void box(const I3 &lo, const I3 &hi, int out, int in, uint32_t leave_out = 0)
  {
    const int64_t x0 = lo[0], y0 = lo[1], z0 = lo[2], x1 = hi[0], y1 = hi[1], z1 = hi[2];
    const std::vector<std::vector<I3>> walls = {
        {{x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}}, {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
        {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}, {{x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}},
        {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}}, {{x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}}};
    for (uint32_t i = 0; i < 6; i++) {
      if (!(leave_out >> i & 1)) {
        add({walls[i]}, out, in, FinKind::Wall);
      }
    }
  }

  void hall()
  {
    box({0, 0, 0}, {80, 48, 40}, Outside, Hall);
    box({8, 8, 8}, {32, 40, 32}, Hall, RoomA, 1u << 5);
    box({12, 28, 12}, {18, 36, 18}, RoomA, Block);
  }

  void room_b(bool pane)
  {
    const int above = RoomB, below = pane ? BelowPane : RoomB;
    add({{{32, 8, 8}, {32, 40, 8}, {56, 40, 8}, {56, 8, 8}}}, Hall, below, FinKind::Wall);
    add({{{32, 8, 32}, {56, 8, 32}, {56, 40, 32}, {32, 40, 32}}}, Hall, above, FinKind::Wall);
    add({{{32, 8, 8}, {56, 8, 8}, {56, 8, 32}, {32, 8, 32}}}, Hall, above, FinKind::Wall);
    add({{{32, 40, 8}, {32, 40, 32}, {56, 40, 32}, {56, 40, 8}}}, Hall, below, FinKind::Wall);
    /* the end walls have an edge where the partition meets them */
    add({{{32, 8, 8}, {32, 40, 8}, {32, 40, 32}}}, below, RoomA, FinKind::Wall);
    add({{{32, 8, 8}, {32, 40, 32}, {32, 8, 32}}}, above, RoomA, FinKind::Wall);
    add({{{56, 8, 8}, {56, 40, 8}, {56, 40, 32}}}, Hall, below, FinKind::Wall);
    add({{{56, 8, 8}, {56, 40, 32}, {56, 8, 32}}}, Hall, above, FinKind::Wall);
    add({{{32, 8, 8}, {56, 8, 8}, {56, 40, 32}, {32, 40, 32}}, {{40, 20, 17}, {40, 28, 23}, {48, 28, 23}, {48, 20, 17}}}, above,
        below, FinKind::Partition);
    if (pane) {
      add({{{40, 20, 17}, {48, 20, 17}, {48, 28, 23}, {40, 28, 23}}}, above, below, FinKind::Pane);
    }
  }

  void hut()
  {
    add({{{100, 0, 0}, {124, 24, 0}, {124, 0, 0}}}, Outside, HutEast, FinKind::Wall);
    add({{{100, 0, 0}, {100, 24, 0}, {124, 24, 0}}}, Outside, HutWest, FinKind::Wall);
    add({{{100, 0, 24}, {124, 0, 24}, {124, 24, 24}}}, Outside, HutEast, FinKind::Wall);
    add({{{100, 0, 24}, {124, 24, 24}, {100, 24, 24}}}, Outside, HutWest, FinKind::Wall);
    add({{{100, 0, 0}, {124, 0, 0}, {124, 0, 24}, {100, 0, 24}}}, Outside, HutEast, FinKind::Wall);
    add({{{124, 0, 0}, {124, 24, 0}, {124, 24, 24}, {124, 0, 24}}}, Outside, HutEast, FinKind::Wall);
    add({{{100, 24, 0}, {100, 24, 24}, {124, 24, 24}, {124, 24, 0}}}, Outside, HutWest, FinKind::Wall);
    add({{{100, 0, 0}, {100, 0, 24}, {100, 24, 24}, {100, 24, 0}}}, Outside, HutWest, FinKind::Wall);
    add({{{100, 0, 0}, {124, 24, 0}, {124, 24, 24}, {100, 0, 24}}}, HutEast, HutWest, FinKind::HutPartition);
  }

  void fins()
  {
    /* in room A: a curtain, a shelf on its lower edge, and a fin on the block's outside */
    fin({{8, 8, 32}, {32, 8, 32}, {28, 20, 16}, {12, 20, 16}}, RoomA);
    fin({{12, 20, 16}, {28, 20, 16}, {28, 27, 16}, {12, 27, 16}}, RoomA);
    fin({{12, 28, 18}, {18, 28, 18}, {18, 22, 10}, {12, 22, 10}}, RoomA);
    fin({{12, 28, 12}, {12, 36, 12}, {16, 34, 16}, {16, 30, 16}}, Block);
    /* in the hall: on its own wall, and on the outside of room B */
    fin({{80, 0, 0}, {80, 0, 40}, {72, 12, 36}, {72, 12, 4}}, Hall);
    fin({{56, 8, 32}, {56, 40, 32}, {66, 36, 38}, {66, 12, 38}}, Hall);
    fin({{56, 8, 8}, {56, 40, 8}, {70, 36, 8}, {70, 12, 8}}, Hall);
    /* Covers both halves of the hut and the roof of the hut. */
    fin({{124, 0, 0}, {124, 0, 24}, {118, 4, 20}, {118, 4, 4}}, HutEast);
    fin({{100, 24, 0}, {100, 24, 24}, {104, 18, 20}, {104, 18, 4}}, HutWest);
    fin({{100, 0, 24}, {124, 0, 24}, {120, -9, 36}, {104, -9, 36}}, Outside);
  }

  /** The whole-numbered points of the fins and partitions, which are convex but for the window. */
  void collect_fin_points()
  {
    for (size_t f = 0; f < faces.size(); f++) {
      if (faces[f].kind == FinKind::Wall) {
        continue;
      }
      const std::vector<FinCorner> &loop = faces[f].loops[0];
      const I3 a = loop[0].at, n = cross(minus(loop[1].at, a), minus(loop[2].at, a));
      I3 lo = a, hi = a, p;
      for (const FinCorner &c : loop) {
        for (int i = 0; i < 3; i++) {
          lo[i] = std::min(lo[i], c.at[i]);
          hi[i] = std::max(hi[i], c.at[i]);
        }
      }
      for (p[0] = lo[0]; p[0] <= hi[0]; p[0]++) {
        for (p[1] = lo[1]; p[1] <= hi[1]; p[1]++) {
          for (p[2] = lo[2]; p[2] <= hi[2]; p[2]++) {
            bool in = dot(minus(p, a), n) == 0, corner = false;
            for (size_t i = 0; in && i < loop.size(); i++) {
              const I3 u = loop[i].at, v = loop[(i + 1) % loop.size()].at;
              in = dot(cross(minus(v, u), minus(p, u)), n) >= 0;
              corner = corner || p == u;
            }
            const bool window = faces[f].kind == FinKind::Partition && p[0] > 40 && p[0] < 48 && p[1] > 20 && p[1] < 28;
            if (in && !window) {
              fin_points_.push_back({p, f, corner});
            }
          }
        }
      }
    }
  }

  bool random_sheet(SplitMix64 &r)
  {
    const Zone &z = zones_[size_t(r.below(zones_.size()))];
    const bool flat = r.below(4) == 0; /* on the plane of a fin */
    const uint32_t shape = uint32_t(r.below(3));
    std::vector<FinCorner> c;
    std::set<size_t> welded;
    const auto fin_point = [&](size_t fin) -> const FinPoint * {
      for (int tries = 0; tries < 200; tries++) {
        const FinPoint &p = fin_points_[size_t(r.below(fin_points_.size()))];
        if (z.side(p.at) != 0 && (fin == size_t(-1) || p.fin == fin)) {
          return &p;
        }
      }
      return nullptr;
    };
    size_t fin = size_t(-1);
    for (int i = 0; i < (shape == 2 ? 4 : 3); i++) {
      if (flat || r.coin()) {
        const FinPoint *p = fin_point(fin);
        if (!p) {
          return false;
        }
        fin = flat ? p->fin : fin;
        /* shares a corner with the fin, but never two: they could be the ends of an edge */
        bool weld = p->corner && !flat;
        for (size_t f = 0; weld && f < faces.size(); f++) {
          for (const auto &l : faces[f].loops) {
            const bool here = std::find(l.begin(), l.end(), FinCorner{p->at, 0}) != l.end();
            weld = weld && !(here && welded.count(f));
          }
        }
        for (size_t f = 0; weld && f < faces.size(); f++) {
          for (const auto &l : faces[f].loops) {
            if (std::find(l.begin(), l.end(), FinCorner{p->at, 0}) != l.end()) {
              welded.insert(f);
            }
          }
        }
        c.push_back({p->at, weld ? 0 : next_own_++});
        continue;
      }
      I3 p;
      for (int a = 0; a < 3; a++) {
        p[a] = c.empty() ? r.range(z.lo[a], z.hi[a]) : c[0].at[a] + r.range(-6, 6);
      }
      c.push_back({p, next_own_++});
    }
    const I3 n = cross(minus(c[1].at, c[0].at), minus(c[2].at, c[0].at));
    if (n == I3{}) {
      return false;
    }
    if (shape == 1) { /* a parallelogram */
      const I3 d = minus(c[0].at, minus(c[1].at, c[2].at));
      c.push_back({d, next_own_++});
    }
    else if (shape == 2 && dot(n, minus(c[3].at, c[0].at)) == 0) {
      return false; /* the two triangles could lie on each other */
    }
    for (const FinCorner &p : c) {
      if (z.side(p.at) == 0 || z.side(p.at) != z.side(c[0].at)) {
        return false;
      }
    }
    const int label = z.side(c[0].at) > 0 ? z.front : z.back;
    const auto face = [&](std::vector<FinCorner> loop) {
      faces.push_back({{std::move(loop)}, {label, label}, FinKind::Sheet, sheets});
    };
    if (shape == 2) {
      face({c[0], c[1], c[2]});
      face({c[2], c[1], c[3]});
    }
    else {
      face(c);
    }
    sheets++;
    return true;
  }
  uint32_t next_own_ = 1;
};

} // namespace ubertopo::test
